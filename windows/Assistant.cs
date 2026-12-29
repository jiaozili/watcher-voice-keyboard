using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO.Ports;
using System.Management;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Windows.Forms;

namespace Watcher {
    internal class Caption : Form {
        static string Pick(string zh,string en){return Words.Pick(zh,en);}
        readonly Color mint=Color.FromArgb(80,234,195);
        readonly Color ink=Color.FromArgb(13,23,39);
        readonly int[] level=new int[25];
        string state="",caption="",port="";
        int frames;
        Font title=new Font("Microsoft YaHei UI",10,FontStyle.Bold);
        Font text=new Font("Microsoft YaHei UI",14);
        Font small=new Font("Microsoft YaHei UI",9);
        public Action Cancel;
        internal string Mode="原文";
        public Caption(){
            Text="Watcher Voice Keyboard";
            FormBorderStyle=FormBorderStyle.None;ShowInTaskbar=false;TopMost=true;
            BackColor=ink;DoubleBuffered=true;AutoScaleMode=AutoScaleMode.None;
            using(var g=CreateGraphics()){
                ClientSize=new Size((int)(504*g.DpiX/96),(int)(160*g.DpiY/96));
            }
            using(var path=Rounded(ClientSize.Width,ClientSize.Height,20)){Region=new Region(path);}
        }
        static GraphicsPath Rounded(int w,int h,int r){
            var p=new GraphicsPath();
            p.AddArc(0,0,r,r,180,90);p.AddArc(w-r,0,r,r,270,90);
            p.AddArc(w-r,h-r,r,r,0,90);p.AddArc(0,h-r,r,r,90,90);p.CloseFigure();return p;
        }
        protected override bool ShowWithoutActivation {get{return true;}}
        protected override CreateParams CreateParams {
            get{var cp=base.CreateParams;cp.ExStyle|=0x08000000|0x80;return cp;}
        }
        protected override void WndProc(ref Message m){
            if(m.Msg==0x21){m.Result=(IntPtr)3;return;}
            base.WndProc(ref m);
        }
        protected override void OnMouseClick(MouseEventArgs e){
            if(Cancel!=null)Cancel();Hide();
        }
        public void Display(string next,string body,string source){
            Prepare(next,body,source);
            if(!Visible){
                Rectangle area=Screen.FromHandle(Foreground()).WorkingArea;
                Location=new Point(area.Left+(area.Width-Width)/2,area.Bottom-Height-48);
                Show();
            }
            Invalidate();
        }
        internal void Prepare(string next,string body,string source){
            if(state!="listening" && next=="listening"){Array.Clear(level,0,level.Length);frames=0;}
            state=next;caption=body;port=source;
        }
        [DllImport("user32.dll",EntryPoint="GetForegroundWindow")]static extern IntPtr Foreground();
        public void UpdateMeter(int n,int tick){
            Array.Copy(level,1,level,0,level.Length-1);level[level.Length-1]=n;
            frames=tick;Invalidate();
        }
        protected override void OnPaint(PaintEventArgs e){PaintCard(e.Graphics);}
        internal void PaintCard(Graphics g){
            var saved=g.Save();
            g.Clear(ink);
            g.ScaleTransform(ClientSize.Width/504f,ClientSize.Height/160f);
            g.SmoothingMode=SmoothingMode.AntiAlias;
            bool active=state=="listening"||state=="waiting"||state=="edit";
            var color=state=="cancel"||state=="error"?Color.FromArgb(255,172,136):
                      state=="done"?mint:Color.FromArgb(207,182,255);
            using(var high=new SolidBrush(color))
            using(var light=new SolidBrush(Color.FromArgb(163,185,207)))
            using(var pale=new SolidBrush(Color.FromArgb(239,246,255)))
            using(var rule=new Pen(Color.FromArgb(37,55,75)))
            using(var right=new StringFormat{Alignment=StringAlignment.Far}){
                g.FillEllipse(high,22,23,9,9);
                g.DrawString(Mode+"   ·   "+(state=="edit"?Pick("处理中","Processing"):state=="listening"?Pick("正在听","Listening"):state=="waiting"?Pick("正在转写","Transcribing"):
                    state=="done"?Pick("已输入","Inserted"):state=="cancel"?Pick("已取消","Canceled"):state=="error"?Pick("请检查","Check input"):Pick("语音键盘","Voice Keyboard")),title,high,40,15);
                if(active){
                    g.DrawString(port,small,light,272,18,right);
                    for(int i=0;i<level.Length;i++){
                        int h=3+level[i]*23/100;
                        g.FillRectangle(high,296+i*5,27-h/2,3,h);
                    }
                    g.DrawString(String.Format("{0:00}:{1:00}",frames/600,(frames/10)%60),small,light,482,18,right);
                }else g.DrawString(port,small,light,482,18,right);
                string show=String.IsNullOrWhiteSpace(caption)?Pick("正在等待识别结果…","Waiting for speech…"):caption;
                // Leave the newest words in view. The full result goes to the target.
                using(var fmt=new StringFormat{FormatFlags=StringFormatFlags.LineLimit}){
                    int chars,lines;
                    if(show.Length>110)show=show.Substring(show.Length-110);
                    g.MeasureString(show,text,new SizeF(460,65),fmt,out chars,out lines);
                    while(chars<show.Length && show.Length>3){
                        int drop=Math.Min(show.Length-1,Math.Max(2,show.Length-chars+1));
                        if(char.IsLowSurrogate(show[drop]))drop++;
                        show="…"+show.Substring(drop);
                        g.MeasureString(show,text,new SizeF(460,65),fmt,out chars,out lines);
                    }
                    g.DrawString(show,text,pale,new RectangleF(20,49,464,65),fmt);
                }
                g.DrawLine(rule,22,117,482,117);
                g.DrawString(active?Pick("点 Watcher 上的「取消」或按 Esc","Tap Cancel on Watcher or press Esc"):
                    Pick("按住滚轮说话，或点屏幕开始录音","Hold the wheel or tap Record"),small,light,20,128);
                g.DrawString(Pick("不会自动发送","No auto-send"),small,light,482,128,right);
            }
            g.Restore(saved);
        }
    }

    internal sealed partial class Helper : ApplicationContext {
        static string Pick(string zh,string en){return Words.Pick(zh,en);}
        readonly Dictation session=new Dictation();
        readonly EventWaitHandle wake=new EventWaitHandle(false,EventResetMode.AutoReset,@"Local\WatcherVoiceKeyboard.Show");
        readonly EventWaitHandle connected=new EventWaitHandle(false,EventResetMode.ManualReset,@"Local\WatcherVoiceKeyboard.Ready");
        readonly Target target=new Target();
        readonly Caption card=new Caption();
        readonly NotifyIcon tray=new NotifyIcon();
        readonly System.Windows.Forms.Timer clock=new System.Windows.Forms.Timer();
        readonly Stopwatch time=Stopwatch.StartNew();
        readonly StringBuilder buffer=new StringBuilder();
        readonly string preferred;
        readonly bool quietStartup;
        SerialPort serial;
        long closeAt,scanAt,opened;
        bool dropping,paused,scanPending,closing;
        string shown="";
        int boot;
        Pairing pairing=Pairing.Load();
        Wireless air;
        bool useAir,forceUsb,offered,wrongPair,deviceWantsAir=true,version21;
        long nextTry,usbSeen,offerDeadline;
        string linkName {get{return useAir?"Wi-Fi":serial==null?Pick("离线","Offline"):"USB";}}
        readonly EventWaitHandle wifiReady=new EventWaitHandle(false,EventResetMode.ManualReset,@"Local\WatcherVoiceKeyboard.Wireless");
        readonly EventWaitHandle endSignal=new EventWaitHandle(false,EventResetMode.AutoReset,@"Local\WatcherVoiceKeyboard.ExitV2");
        public Helper(string preferredPort,bool atLogin){
            preferred=preferredPort;
            quietStartup=atLogin;
            var h=card.Handle;
            card.Cancel=delegate{session.Cancel(Pick("已取消","Canceled"));};
            session.Capture=delegate{return !configuring && target.Capture();};session.StillFocused=target.Same;
            session.Partial=delegate{return target.Partial;};
            session.Insert=target.Insert;session.View=View;session.Meter=card.UpdateMeter;
            session.Write=Send;
            var menu=new ContextMenuStrip();
            menu.Items.Add("查看连接状态",null,delegate{if(!session.Active)Status(true);});
            var toggle=new ToolStripMenuItem("暂停输入"){CheckOnClick=true};
            toggle.CheckedChanged+=delegate{paused=toggle.Checked;ClosePort();Status(true);};
            menu.Items.Add(toggle);
            menu.Items.Add("设置 Watcher Wi-Fi…",null,delegate{ConfigureWifi();});
            menu.Items.Add("重新连接",null,delegate{ClosePort();scanAt=nextTry=0;});
            menu.Items.Add("重新配对无线连接",null,delegate{
                if(serial==null || session.Active){View("error",Pick("请先连接底部 USB，结束录音后重试","Connect the bottom USB port and finish recording first."));return;}
                if(MessageBox.Show(Pick("重新配对后，原电脑将失去无线连接。继续吗？","Replace the current computer pairing?"),"Watcher",MessageBoxButtons.YesNo)!=DialogResult.Yes)return;
                DropAir();forceUsb=true;
                var delay=new System.Windows.Forms.Timer{Interval=1100};
                delay.Tick+=delegate{
                    delay.Stop();delay.Dispose();
                    try{if(serial!=null)serial.WriteLine("VK2 UNPAIR");}catch(Exception){}
                    offered=false;forceUsb=false;nextTry=time.ElapsedMilliseconds+7500;
                };
                delay.Start();
            });
            var startup=new ToolStripMenuItem("登录 Windows 时启动"){Visible=LoginStart.Installed};
            startup.Click+=delegate{
                try{LoginStart.Set(!startup.Checked);startup.Checked=LoginStart.Enabled();}
                catch(Exception){MessageBox.Show(Pick("无法更改登录启动设置，请检查 Windows 启动应用。","Could not change this preference. Check Startup apps in Windows."),"Watcher Voice Keyboard");}
            };
            menu.Items.Add(startup);
            menu.Items.Add("退出",null,delegate{ExitThread();});
            menu.Opening+=delegate{
                if(LoginStart.Installed){
                    try{startup.Checked=LoginStart.Enabled();startup.Enabled=true;}
                    catch(Exception){startup.Enabled=false;}
                }
                string[] zh={"查看连接状态","暂停输入","设置 Watcher Wi-Fi…","重新连接","重新配对无线连接","登录 Windows 时启动","退出"};
                string[] en={"Connection status","Pause input","Set up Watcher Wi-Fi…","Reconnect","Pair this PC again","Start when I sign in to Windows","Exit"};
                for(int i=0;i<menu.Items.Count;i++)menu.Items[i].Text=(Words.English?en:zh)[i];
            };
            tray.Icon=System.Drawing.Icon.ExtractAssociatedIcon(Application.ExecutablePath);
            tray.Text="Watcher 语音键盘";tray.ContextMenuStrip=menu;
            tray.MouseClick+=delegate(object sender,MouseEventArgs e){if(e.Button==MouseButtons.Left&&!session.Active)Status(true);};
            tray.Visible=true;
            clock.Interval=35;clock.Tick+=delegate{Poll();};clock.Start();
        }
        void View(string type,string caption){
            card.Mode=session.ModeName;
            card.Display(type,caption,linkName);
            closeAt=session.Active?0:time.ElapsedMilliseconds+(type=="error"?4500:2300);
        }
        void Status(bool force){
            string msg=paused?Pick("已暂停","Paused"):serial==null && !useAir ?
                (pairing==null?Pick("请用底部 USB 接口连接 Watcher","Use the bottom USB port"):Pick("请连接同一局域网，或用 USB 重新连接","Use the same LAN or reconnect USB")):
                wrongPair && !useAir?Pick("USB 可用，请从托盘重新配对无线连接","Use USB and pair this PC again"):
                session.Status==null?Pick("正在识别 Watcher","Looking for Watcher"):Messages.For(session.Status);
            if(!paused && session.Status=="idle")msg=session.ModeName+" · "+linkName+"   "+msg;
            string ti="Watcher · "+msg;
            if(ti.Length>63)ti=ti.Substring(0,62)+"…";
            if(tray.Text!=ti)tray.Text=ti;
            if(force || (!quietStartup && msg!=shown && !session.Active && !card.Visible &&
                    (session.Status=="idle"||session.Status=="config"||session.Status=="hardware"||shown=="")))
                View("status",msg);
            if(msg!=shown){if(session.Status=="idle")connected.Set(); else connected.Reset();}
            shown=msg;
        }
        void Send(string line){
            if(useAir){if(air!=null)air.Send(line);return;}
            if(serial!=null && serial.IsOpen)serial.WriteLine(line);
        }
        void DropUsb(){
            SerialPort old=serial;serial=null;
            if(old!=null){try{old.Dispose();}catch(Exception){}}
            buffer.Clear();dropping=false;scanAt=time.ElapsedMilliseconds+2200;
            usbSeen=0;offered=false;wrongPair=false;version21=false;deviceWantsAir=true;
            if(!useAir){session.Disconnect();shown="";connected.Reset();}
        }
        void DropAir(){
            if(air!=null)air.Dispose();
            air=null;
            if(useAir){useAir=false;wifiReady.Reset();connected.Reset();session.Disconnect();shown="";}
            nextTry=time.ElapsedMilliseconds+2500;
        }
        void ClosePort(){
            if(session.Active){try{session.Cancel(Pick("连接中断，已取消输入","Disconnected. Input canceled."));}catch(Exception){}}
            DropAir();DropUsb();
        }
        void OnInfo(string[] args,long now){
            if(args.Length!=6 || useAir || session.Active)return;
            SetMode(args[2]);
            string ip=args[4],pin=args[5];
            if(!Pairing.Local(ip) || (session.Status!="idle" && session.Status!="usb") || forceUsb)return;
            if(pin=="-"){
                if(offered){
                    if(offerDeadline>0 && now>offerDeadline){
                        offerDeadline=0;
                        View("error",Pick("无线配对未完成，请重连底部 USB","Pairing incomplete. Reconnect the bottom USB port."));
                    }
                    return;
                }
                DropAir();wrongPair=true;
                offered=true;
                try{
                    string setup;
                    var pending=Pairing.Create(ip,out setup);
                    pending.Save(true);serial.WriteLine(setup);
                    offerDeadline=now+4200;
                }catch(Exception){View("error",Pick("配对失败，USB 输入仍可使用","Pairing failed. USB is available."));}
                return;
            }
            if(pairing==null || pairing.Pin!=pin){
                var confirmed=Pairing.Confirm(pin);
                if(confirmed!=null){pairing=confirmed;nextTry=now;}
            }
            offered=false;offerDeadline=0;
            wrongPair=pairing==null || pairing.Pin!=pin;
            if(!wrongPair && pairing.Ip!=ip){
                DropAir();pairing.Ip=ip;pairing.Save();nextTry=now;
            }
        }
        void SetMode(string mode){
            if(!session.Active && (mode=="0"||mode=="1"||mode=="2"))session.Mode=mode[0]-'0';
        }
        void UiUpdate(string line,bool usb){
            string[] f=line.Split('\t');
            if(f.Length!=5 || (f[2]!="0" && f[2]!="1") || (f[3]!="0" && f[3]!="1"))return;
            Words.English=f[2]=="1";
            if(!usb)return;
            version21=true;
            bool wants=f[3]=="1";
            if(wants!=deviceWantsAir && !session.Active){
                deviceWantsAir=wants;
                if(!wants)DropAir();
                else nextTry=0;
            }
        }
        void PollAir(long now){
            if(air==null){
                if(deviceWantsAir && !forceUsb && !wrongPair && !session.Active && pairing!=null && now>=nextTry)
                    air=new Wireless(pairing);
                return;
            }
            if(air.Dead){DropAir();return;}
            if(!air.Online)return;
            if(!useAir){
                if(session.Active){DropAir();return;}
                session.Disconnect();useAir=true;shown="";connected.Reset();boot=0;
            }
            string line;
            while((line=air.Next())!=null){
                if(line.StartsWith("@VK3\tUI\t"))UiUpdate(line,false);
                else if(line.StartsWith("@VK2\tMODE\t"))SetMode(line.Substring(10));
                else session.Receive(line,now);
            }
            if(session.Status=="idle" && air.Online)wifiReady.Set();else wifiReady.Reset();
            if(session.LastHello!=0 && now-session.LastHello>4050)DropAir();
        }
        void PollUsb(long now){
            if(serial==null){
                if(!scanPending && now>scanAt){scanAt=now+(useAir?12500:3500);Scan();}
                return;
            }
            if(!serial.IsOpen || (usbSeen==0?now-opened>8500:now-usbSeen>4350)){DropUsb();return;}
            if(serial.BytesToRead==0)return;
            foreach(char c in serial.ReadExisting()){
                if(c=='\n'){
                    if(!dropping && buffer.Length>0){
                        string line=buffer.ToString();
                        if(line.StartsWith("@VK1\tHELLO\t")){
                            usbSeen=now;
                            if(useAir && version21)serial.WriteLine("VK1 PING");
                        }
                        if(line.StartsWith("@VK3\tUI\t"))UiUpdate(line,true);
                        else if(line.StartsWith("{") && configuring)ConfigReply(line);
                        else if(line.StartsWith("@VK2\tINFO\t"))OnInfo(line.Split('\t'),now);
                        else if(!useAir)session.Receive(line,now);
                    }
                    buffer.Clear();dropping=false;
                }else if(c!='\r' && !dropping){
                    if(buffer.Length<15000)buffer.Append(c);
                    else{dropping=true;if(!useAir)session.Cancel(Pick("数据超长","Data too long"));}
                }
            }
        }
        internal static string Detect(string pref){
            var list=new List<string>();
            using(var search=new ManagementObjectSearcher("SELECT Name FROM Win32_PnPEntity WHERE Name LIKE '%CH342%'")){
                using(var rows=search.Get()){
                    foreach(ManagementObject dev in rows){
                        string name=Convert.ToString(dev["Name"]);
                        var m=Regex.Match(name,@"SERIAL-B.*\((COM[0-9]+)\)",RegexOptions.IgnoreCase);
                        if(m.Success)list.Add(m.Groups[1].Value);
                    }
                }
            }
            if(pref!=null)return list.Contains(pref)?pref:null;
            return list.Count==1?list[0]:null;
        }
        void Scan(){
            scanPending=true;
            ThreadPool.QueueUserWorkItem(delegate{
                string found=null;
                try{found=Detect(preferred);}catch(Exception){}
                try{card.BeginInvoke((Action)delegate{
                    scanPending=false;
                    if(closing||paused||found==null||serial!=null)return;
                    try{
                        serial=new SerialPort(found,115200,Parity.None,8,StopBits.One);
                        serial.Encoding=Encoding.ASCII;serial.DtrEnable=false;serial.RtsEnable=false;
                        serial.WriteTimeout=300;serial.ReadTimeout=100;serial.ReadBufferSize=65536;
                        serial.Open();opened=time.ElapsedMilliseconds;if(!useAir)boot=0;
                    }catch(Exception){DropUsb();}
                });}catch(InvalidOperationException){}
            });
        }
        void Poll(){
            long now=time.ElapsedMilliseconds+1;
            if(closeAt>0 && now>closeAt && !session.Active){card.Hide();closeAt=0;}
            if(wake.WaitOne(0) && !session.Active)Status(true);
            if(endSignal.WaitOne(0) && !session.Active && !configuring){ExitThread();return;}
            if(paused)return;
            try{
                session.Tick(now,Target.Down(27));
                PollAir(now);
                try{PollUsb(now);}catch(Exception){DropUsb();}
                Status(false);
                if(!quietStartup && boot==0 && session.Status=="idle" && !session.Active){boot=1;Status(true);}
            }catch(Exception){ClosePort();}
        }
        protected override void ExitThreadCore(){
            closing=true;clock.Stop();ClosePort();wifiReady.Dispose();endSignal.Dispose();wake.Dispose();connected.Dispose();tray.Visible=false;tray.Dispose();card.Dispose();base.ExitThreadCore();
        }
    }
    static class Program {
        [STAThread] static void Main(string[] args) {
            bool atLogin=args.Length==1 && String.Equals(args[0],LoginStart.Argument,StringComparison.OrdinalIgnoreCase);
            bool first;
            using(var gate=new Mutex(true,@"Local\WatcherVoiceKeyboard.V1",out first)){
                if(!first){
                    if(atLogin)return;
                    EventWaitHandle wake;
                    if(EventWaitHandle.TryOpenExisting(@"Local\WatcherVoiceKeyboard.Show",out wake))
                        using(wake){wake.Set();}
                    return;
                }
                Application.EnableVisualStyles();
                Application.SetCompatibleTextRenderingDefault(false);
                Words.English=System.Globalization.CultureInfo.CurrentUICulture.TwoLetterISOLanguageName!="zh";
                Application.Run(new Helper(args.Length==1 && !atLogin?args[0].ToUpperInvariant():null,atLogin));
            }
        }
    }
}


