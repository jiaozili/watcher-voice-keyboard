using System;
using System.Text;
using System.Drawing;
using System.Collections.Generic;
using System.IO;
namespace Watcher {
    internal static class Tests {
        static int checks;
        static void Assert(bool value,string name) {
            if(!value) throw new Exception(name); ++checks;
        }
        const string id="00000000aabbccdd";
        static string Line(string token,int index,string type,string body) {
            string part="@VK1\t"+token+"\t"+index+"\t"+type+"\t"+body;
            return part+"\t"+Dictation.Hash(part).ToString("x8");
        }
        static string Payload(int n,int rev,string text) {
            return n+","+rev+","+BitConverter.ToString(Encoding.UTF8.GetBytes(text)).Replace("-","").ToLowerInvariant();
        }
        [STAThread] public static void Main(string[] args){
            var d=new Dictation();
            bool focus=true;
            string last="",shown="",state="";
            var writes=new List<string>();
            var inserts=new List<string>();
            d.Write=delegate(string x){last=x;writes.Add(x);};
            d.View=delegate(string s,string body){shown=body;state=s;};
            d.Capture=d.StillFocused=delegate{return focus;};
            d.Insert=delegate(string s){inserts.Add(s);return true;};
            d.Meter=delegate(int a,int b){};
            Action<string> rx=delegate(string line){d.Receive(line,100);};
            rx("ESP boot message");rx(Line(id,0,"B",""));Assert(!d.Active,"no handshake");
            rx("@VK1\tHELLO\tidle");Assert(last=="VK1 PING","hello");
            rx(Line(id,0,"B",""));Assert(last=="VK1 G "+id,"go");
            rx(Line(id,1,"P",Payload(2,1,"界")));rx(Line(id,2,"P",Payload(1,2,"你")));
            rx(Line(id,3,"P",Payload(1,1,"旧")));
            Assert(shown=="你界" && inserts.Count==0,"out of order segments and revision");
            rx(Line(id,4,"F",Payload(1,3,"你好，")));
            rx(Line(id,5,"P",Payload(1,4,"overwrite")));
            Assert(shown=="你好，界" && inserts.Count==0,"freeze finals");
            rx(Line(id,6,"R",""));Assert(d.IsReleased && d.Active && state=="waiting","release");
            rx(Line(id,7,"F",Payload(2,3,"Codex!\r\n今天\t🙂")));
            rx(Line(id,8,"D",""));rx(Line(id,8,"D",""));rx(Line(id,0,"B",""));
            Assert(inserts.Count==1 && last=="VK1 Y "+id && !d.Active,"once");
            Assert(inserts[0]=="你好，Codex!  今天 🙂","no submit");
            Assert(Target.PacketTest(inserts[0]),"Windows Unicode event layout");
            string[] cases={"cancel","esc","focus","late","drop","gap","error","empty","partial","bad","early","unknown","blocked","no-hello","disconnect","click","malformed"};
            int c=0;
            foreach(string name in cases){
                string x=(++c).ToString("x16");
                rx("@VK1\tHELLO\tidle");
                focus=name!="blocked";rx(Line(x,0,"B",""));
                rx(Line(x,1,name=="partial"?"P":"F",Payload(0,1,name=="empty"?"":"禁止输入")));
                switch(name){
                    case "cancel":rx(Line(x,2,"X",""));break;
                    case "esc":d.Tick(123,true);break;
                    case "focus":focus=false;d.Tick(123,false);focus=true;break;
                    case "late":d.Tick(120000,false);break;
                    case "drop":rx("@VK1\tHELLO\tusb");break;
                    case "gap":rx(Line(x,4,"R",""));break;
                    case "error":rx(Line(x,2,"E","quota"));break;
                    case "bad":rx(Line(x,2,"R","").Replace("\tR\t","\tD\t"));break;
                    case "early":rx(Line(x,2,"D",""));break;
                    case "unknown":rx(Line(x,2,"Z",""));break;
                    case "no-hello":d.Tick(4500,false);break;
                    case "disconnect":d.Disconnect();break;
                    case "click":d.Cancel("test");break;
                    case "malformed":rx(Line(x,2,"F","1,1,c3"));break;
                }
                rx(Line(x,2,"R",""));rx(Line(x,3,"D",""));
                Assert(inserts.Count==1&&!d.Active,name);
            }
            using(var form=new Caption())using(var pic=new Bitmap(form.Width,form.Height))
            using(var g=Graphics.FromImage(pic)){
                // Render off-screen. No foreground changes or input to the real desktop.
                form.Prepare("listening","帮我整理一下今天的项目进度，列出已经完成的功能。","USB");
                for(int i=0;i<25;i++)form.UpdateMeter((i*37)%100,i);
                form.PaintCard(g);
                Assert(pic.Width>400,"render");
                if(args.Length>0)pic.Save(Path.Combine(args[0],"caption.png"));
            }
            if(args.Length>1 && args[1]!="-")Assert(Helper.Detect(null)==args[1],"identify the sole Watcher B port");
            if(args.Length>2){
                focus=true;
                foreach(var line in File.ReadAllLines(args[2]))rx(line);
                Assert(!d.Active&&inserts.Count==2&&inserts[1]=="你好，Codex！","firmware to Windows");
                Assert(last=="VK1 Y ffffffffaaaa1111","reply to Watcher");
            }
            for(int mode=1;mode<=2;mode++){
                string tok=(100+mode).ToString("x16");
                int before=inserts.Count;
                rx("@VK1\tHELLO\tidle");
                rx(Line(tok,0,"B",mode.ToString()));
                rx(Line(tok,1,"F",Payload(1,1,"今天天气怎么，怎么样")));
                rx(Line(tok,2,"R",""));rx(Line(tok,3,"L",""));
                Assert(state=="edit"&&inserts.Count==before,"wait for AI");
                string result=mode==1?"今天天气怎么样？":"How is the weather today?";
                rx(Line(tok,4,"T",Payload(0,1,result)));
                rx(Line(tok,5,"D",""));rx(Line(tok,5,"D",""));
                Assert(inserts.Count==before+1 && inserts[before]==result,"only transformed output");
                tok=(200+mode).ToString("x16");
                rx(Line(tok,0,"B",mode.ToString()));rx(Line(tok,1,"F",Payload(0,1,"text")));
                rx(Line(tok,2,"R",""));rx(Line(tok,3,"L",""));
                if(mode==1)d.Cancel("cancel");else rx(Line(tok,4,"E","ai_error"));
                rx(Line(tok,4,"T",Payload(0,1,result)));rx(Line(tok,5,"D",""));
                Assert(!d.Active && inserts.Count==before+1,"cancel and server failure suppress text");
            }
            Words.English=true;
            Assert(d.ModeName=="Translate" && Messages.For("done")=="Inserted","language switches without mode change");
            Assert(Helper.ValidWifi("办公室 Wi-Fi","12345678"),"unicode network");
            Assert(!Helper.ValidWifi(new string('网',11),"12345678") && !Helper.ValidWifi("office","123"),"network byte limits");
            string cfg=Helper.ConfigLine("probe","set",new{wifi_ssid="中文 \"WiFi\""});
            Assert(cfg.Contains("\\u4e2d") && cfg.Contains("config.set") && !cfg.Contains("中文"),"ASCII-safe config");
            var cfgObj=new System.Web.Script.Serialization.JavaScriptSerializer().DeserializeObject(cfg) as Dictionary<string,object>;
            Assert((string)((Dictionary<string,object>)cfgObj["values"])["wifi_ssid"]=="中文 \"WiFi\"","lossless config");
            for(int n=0;n<4;n++){
                string x=(500+n).ToString("x16");
                int before=inserts.Count;
                focus=true;
                rx("@VK1\tHELLO\tidle");
                rx(Line(x,0,"B","1"));rx(Line(x,1,"F",Payload(0,1,"original")));
                rx(Line(x,2,"R",""));rx(Line(x,3,"L",""));
                if(n==0)rx(Line(x,4,"O",""));
                if(n==1){rx(Line(x,4,"X",""));rx(Line(x,5,"O",""));}
                if(n==2){focus=false;d.Tick(101,false);Assert(last=="VK1 M "+x,"focus feedback");focus=true;}
                if(n==3)rx(Line(x,4,"D",""));
                rx(Line(x,5,"D",""));rx(Line(x,5,"D",""));
                Assert(!d.Active && inserts.Count==before+(n==0?1:0),"explicit fallback only");
                if(n==0)Assert(inserts[before]=="original","source text unchanged");
            }
            d.Insert=delegate{return false;};d.Partial=delegate{return true;};
            string uncertain="000000000000beef";
            rx(Line(uncertain,0,"B","0"));rx(Line(uncertain,1,"F",Payload(0,1,"sample")));
            rx(Line(uncertain,2,"R",""));rx(Line(uncertain,3,"D",""));
            Assert(last=="VK1 U "+uncertain && !d.Active,"partial input never retried");
            Words.English=false;
            string wire;
            var local=Pairing.Create("192.168.10.12",out wire);
            var fields=wire.Split(' ');
            Assert(local.Pin.Length==64 && local.Token.Length==64 &&
                fields.Length==5 && fields[2]==local.Token && fields[3].Length<2048 && fields[4].Length<1024,"USB pair format");
            Assert(fields[4].Length==242 && fields[4].StartsWith("30770201010420") &&
                fields[4].Substring(78,36)=="a00a06082a8648ce3d030107a14403420004","Watcher EC key format");
            byte[] pub=new byte[fields[3].Length/2];
            for(int i=0;i<pub.Length;i++)pub[i]=Convert.ToByte(fields[3].Substring(i*2,2),16);
            using(var cert=new System.Security.Cryptography.X509Certificates.X509Certificate2(pub)){
                Assert(local.Matches(cert),"pin");
                Assert("04"+fields[4].Substring(114)==Pairing.Hex(cert.GetPublicKey()),"pairing public key matches");
                local.Pin=new string('0',64);Assert(!local.Matches(cert),"reject unpaired device");
            }
            Assert(Pairing.Local("192.168.2.3")&&!Pairing.Local("8.8.8.8")&&!Pairing.Local("localhost"),"local addresses only");
            const string exe=@"D:\Sample User\语音键盘\WatcherVoice.exe";
            Assert(LoginStart.Command(exe)=="\""+exe+"\" --startup","quote login executable separately");
            string keyName=@"Software\WatcherVoiceTest-"+Guid.NewGuid().ToString("N");
            using(var hive=Microsoft.Win32.Registry.CurrentUser){
                try {
                    using(var key=hive.CreateSubKey(keyName)){
                        Assert(!LoginStart.Matches(key,exe),"opt-out has no login command");
                        LoginStart.Change(key,exe,true);
                        Assert(LoginStart.Matches(key,exe),"login enabled");
                        LoginStart.Change(key,exe,true);
                        Assert(key.ValueCount==1,"idempotent startup");
                        LoginStart.Change(key,exe,false);
                        Assert(key.ValueCount==0,"login disabled");
                        key.SetValue(LoginStart.Name,"unrelated");
                        foreach(bool enable in new[]{true,false}){
                            bool refused=false;
                            try{LoginStart.Change(key,exe,enable);}catch(InvalidOperationException){refused=true;}
                            Assert(refused && (string)key.GetValue(LoginStart.Name)=="unrelated","leave unrelated startup value alone");
                        }
                    }
                }finally{hive.DeleteSubKey(keyName,false);}
            }
            Console.WriteLine("PASS "+checks+" checks / fake serial + captured sink / no network, no real typing");
        }
    }
}



