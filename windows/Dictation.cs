using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;

namespace Watcher {
    internal static class Words {
        public static bool English;
        public static string Pick(string zh,string en){return English?en:zh;}
    }
    // The serial reader feeds this class on the UI thread. Only the final
    // transaction can call Insert. Save nothing to disk or the clipboard.
    internal sealed class Dictation {
        internal Action<string> Write;
        internal Func<bool> Capture, StillFocused;
        internal Func<string,bool> Insert;
        internal Action<string,string> View;
        internal Action<int,int> Meter;
        internal string Token {get;private set;}
        internal bool Active {get {return Token!=null;}}
        internal string Status {get;private set;}
        internal long LastHello, Started;
        internal bool IsReleased;
        internal int Mode;
        internal string ModeName {get{return Mode==1?Words.Pick("润色","Polish"):Mode==2?Words.Pick("翻译","Translate"):Words.Pick("原文","Dictate");}}
        internal Func<bool> Partial;
        string edited;
        bool requested;
        int next;
        readonly HashSet<string> seen = new HashSet<string>();
        readonly SortedDictionary<int,Part> parts = new SortedDictionary<int,Part>();
        class Part {internal int rev; internal string text; internal bool final;}
        static readonly UTF8Encoding utf8 = new UTF8Encoding(false,true);
        internal static uint Hash(string s) {
            uint h=2166136261u;
            unchecked {foreach(char c in s)h=(h^c)*16777619u;}
            return h;
        }
        static string Decode(string hex) {
            if((hex.Length&1)!=0 || hex.Length>12288)throw new FormatException();
            byte[] a=new byte[hex.Length/2];
            for(int i=0;i<a.Length;i++)a[i]=byte.Parse(hex.Substring(i*2,2),NumberStyles.AllowHexSpecifier,CultureInfo.InvariantCulture);
            string text=utf8.GetString(a);
            var sb=new StringBuilder();
            foreach(char c in text) {
                if(char.IsControl(c)||c=='\u2028'||c=='\u2029')sb.Append(' ');
                else if(!(c>='\u202A'&&c<='\u202E') && !(c>='\u2066'&&c<='\u2069'))sb.Append(c);
            }
            return sb.ToString();
        }
        internal string Text(bool complete) {
            var sb=new StringBuilder();
            foreach(var p in parts.Values){
                if(complete && !p.final)return "";
                sb.Append(p.text);
            }
            if(sb.Length>4096)throw new FormatException();
            return sb.ToString().Trim();
        }
        void Reset() {Token=null;parts.Clear();edited=null;requested=false;next=0;IsReleased=false;}
        void Reply(string code) {Write("VK1 "+code+" "+Token);}
        public void Cancel(string why,string code="X") {
            if(!Active)return;
            string id=Token; Reset();
            Write("VK1 "+code+" "+id);
            View("cancel",why);
        }
        public void Disconnect(){
            if(Active){Reset();View("cancel",Words.Pick("连接已中断，本次未输入","Link lost. Nothing inserted."));}
            LastHello=0; Status=null;
        }
        public void Tick(long now,bool esc) {
            if(!Active)return;
            if(esc)Cancel(Words.Pick("已取消，本次未输入","Canceled. Nothing inserted."));
            else if(now-LastHello>3200 || now-Started>145000)Cancel(Words.Pick("连接超时，本次未输入","Timed out. Nothing inserted."));
            else if(!StillFocused())Cancel(Words.Pick("输入位置已变，本次未输入","Focus changed. Nothing inserted."),"M");
        }
        static int Number(string s){
            return int.Parse(s,NumberStyles.None,CultureInfo.InvariantCulture);
        }
        public void Receive(string line,long now) {
            if(!line.StartsWith("@VK1\t",StringComparison.Ordinal))return;
            try{Parse(line,now);}
            catch(FormatException){Cancel(Words.Pick("数据异常，本次未输入","Invalid data. Nothing inserted."));}
            catch(OverflowException){Cancel(Words.Pick("数据异常，本次未输入","Invalid data. Nothing inserted."));}
            catch(DecoderFallbackException){Cancel(Words.Pick("文本不完整，本次未输入","Incomplete text. Nothing inserted."));}
        }
        void Parse(string line,long now) {
            string[] f=line.Split('\t');
            if(f.Length==3 && f[1]=="HELLO"){
                LastHello=now; Status=f[2]; Write("VK1 PING");
                if(Active && (Status=="usb"||Status=="config"||Status=="wifi"||Status=="clock"||Status=="hardware"))
                    Cancel(Words.Pick("设备已重启或离线","Watcher restarted or went offline."));
                if(Active && Status=="offer")View("edit",Words.Pick("处理失败，请在 Watcher 上选择是否使用原文。","Editing failed. Choose whether to use the original on Watcher."));
                return;
            }
            if(f.Length==5 && f[1]=="LEVEL"){
                if(Active && f[2]==Token)Meter(Math.Min(Number(f[3]),100),Math.Min(Number(f[4]),600));
                return;
            }
            if(f.Length!=6 || f[1].Length!=16 || f[5].Length!=8)return;
            ulong id;
            if(!ulong.TryParse(f[1],NumberStyles.HexNumber,CultureInfo.InvariantCulture,out id))return;
            string head=line.Substring(0,line.LastIndexOf('\t'));
            if(Hash(head).ToString("x8")!=f[5])throw new FormatException();
            int index=Number(f[2]);
            string kind=f[3],data=f[4];
            if(kind=="B"){
                if(index!=0 || seen.Contains(f[1]) || LastHello==0 || now-LastHello>3000)return;
                if(Active)Cancel(Words.Pick("新录音已开始","New recording started."));
                if(data!="" && data!="0" && data!="1" && data!="2")return;
                Mode=data==""?0:Number(data);
                seen.Add(f[1]);Token=f[1];Started=now;next=1;
                if(!Capture()){Cancel(Words.Pick("请先点击电脑输入框","Click a text field first."),"F");return;}
                View("listening",Words.Pick("正在听，请说话","Listening…")); Reply("G");return;
            }
            if(!Active||Token!=f[1]||index<next)return;
            if(index!=next++)throw new FormatException();
            if(kind=="X"||kind=="E"){
                Reset();View(kind=="X"?"cancel":"error",kind=="X"?Words.Pick("已取消，本次未输入","Canceled. Nothing inserted."):Messages.For(data));return;
            }
            if(kind=="R"){
                IsReleased=true; View("waiting",Text(false));return;
            }
            if(kind=="L"){
                if(!IsReleased||Mode==0||requested||Text(true)=="")throw new FormatException();
                requested=true;
                View("edit",Text(true));return;
            }
            if(kind=="O"){
                if(!requested || edited!=null || data!="" || !IsReleased || Text(true)=="")throw new FormatException();
                edited=Text(true);return;
            }
            if(kind=="T"){
                if(!requested||edited!=null||!data.StartsWith("0,1,"))throw new FormatException();
                edited=Decode(data.Substring(4)).Trim();
                if(edited.Length==0 || edited.Length>4096)throw new FormatException();
                View("edit",edited);return;
            }
            if(kind=="P"||kind=="F"){
                if(requested)throw new FormatException();
                string[] fields=data.Split(',');
                if(fields.Length!=3)throw new FormatException();
                int n=Number(fields[0]),r=Number(fields[1]); Part prev;
                if(parts.TryGetValue(n,out prev) && (prev.final||prev.rev>=r))return;
                if(parts.Count>=64&&!parts.ContainsKey(n))throw new FormatException();
                parts[n]=new Part{rev=r,text=Decode(fields[2]),final=kind=="F"};
                View(IsReleased?"waiting":"listening",Text(false));return;
            }
            if(kind!="D" || !IsReleased)throw new FormatException();
            string result=Mode==0?Text(true):(edited??"");
            if(!StillFocused()){Cancel(Words.Pick("输入位置已变，本次未输入","Focus changed. Nothing inserted."),"M");return;}
            string key=Token;Reset();
            bool ok=false;
            bool uncertain=false;
            try {ok=result.Length!=0 && Insert(result); uncertain=result.Length!=0 && !ok && Partial!=null && Partial();}
            finally { Write("VK1 "+(ok?"Y":result.Length==0?"Z":uncertain?"U":"N")+" "+key); }
            View(ok?"done":"error",ok?result:result.Length==0?Words.Pick("没有完整文字，请重试","No complete text. Try again."):
                uncertain?Words.Pick("可能只输入了部分文字，请先检查输入框","Some text may have been inserted. Check the field."):
                Words.Pick("输入受限，请检查光标和窗口权限","Check the cursor and window permissions."));
        }
    }

    internal static class Messages {
        public static string For(string state) {
            switch(state){
                case "idle":return Words.Pick("已就绪，转动滚轮选模式","Ready. Turn the wheel to change modes.");
                case "edit":return Words.Pick("正在处理文字","Processing");
                case "ai_error":return Words.Pick("处理未完成，本次未输入","Processing failed. Nothing inserted.");
                case "wifi":case "network":return Words.Pick("请检查 Watcher 的 Wi-Fi","Check Watcher Wi-Fi");
                case "usb":case "lost":return Words.Pick("等待连接电脑","Waiting for PC");
                case "clock":return Words.Pick("正在校准时间","Setting clock");
                case "auth":case "denied":return Words.Pick("检查语音授权","Checking voice access");
                case "config":return Words.Pick("设备缺少 Wi-Fi 或语音配置","Wi-Fi or voice setup required");
                case "quota":return Words.Pick("请检查语音额度与访问权限","Check voice quota and access");
                case "hardware":return Words.Pick("请检查麦克风或触摸屏","Check microphone and touch screen");
                case "busy":return Words.Pick("语音服务繁忙，请稍后重试","Service busy. Try again later.");
                case "empty":return Words.Pick("没有听清，请再说一次","No speech detected. Try again.");
                case "release":return Words.Pick("已达 60 秒，请结束或取消","60-second limit. Finish or cancel.");
                case "wait":return Words.Pick("正在转写","Transcribing");
                case "talk":return Words.Pick("正在听","Listening");
                case "done":return Words.Pick("已输入","Inserted");
                case "cancel":return Words.Pick("已取消","Canceled");
                case "offer":return Words.Pick("是否使用原文？","Use original?");
                case "prepare":case "startup":return Words.Pick("正在准备","Getting ready");
                case "inserting":return Words.Pick("正在输入","Inserting");
                case "uncertain":return Words.Pick("输入未确认，请先检查输入框","Check the text field first");
                case "moved":case "focus":return Words.Pick("请重新点选输入框","Select a text field");
                default:return Words.Pick("本次未输入，请检查网络与授权","Nothing inserted. Check connection and access.");
            }
        }
    }
}
