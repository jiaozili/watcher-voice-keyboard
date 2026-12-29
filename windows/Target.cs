using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Windows.Automation;
using System.Text;

namespace Watcher {
    internal sealed class Target {
        [StructLayout(LayoutKind.Sequential)]struct GUITHREADINFO {
            public int size,flags;
            public IntPtr active,focus,capture,menu,move,caret;
            public int left,top,right,bottom;
        }
        [StructLayout(LayoutKind.Sequential)]struct KEY {
            public ushort vk,scan;
            public uint flags,time;
            public UIntPtr extra;
        }
        [StructLayout(LayoutKind.Sequential)]struct MOUSE {
            public int x,y; public uint data,flags,time; public UIntPtr extra;
        }
        [StructLayout(LayoutKind.Explicit)]struct DATA {
            [FieldOffset(0)] public MOUSE mouse;
            [FieldOffset(0)] public KEY key;
        }
        [StructLayout(LayoutKind.Sequential)]struct INPUT { public int type; public DATA data; }
        [DllImport("user32.dll")]static extern IntPtr GetForegroundWindow();
        [DllImport("user32.dll")]static extern uint GetWindowThreadProcessId(IntPtr h,out uint pid);
        [DllImport("user32.dll")]static extern bool GetGUIThreadInfo(uint thread,ref GUITHREADINFO info);
        [DllImport("user32.dll")]static extern uint SendInput(uint count,INPUT[] input,int size);
        [DllImport("user32.dll")]static extern short GetAsyncKeyState(int key);
        [DllImport("user32.dll",CharSet=CharSet.Unicode)]static extern int GetClassName(IntPtr h,StringBuilder name,int count);
        [DllImport("user32.dll",EntryPoint="GetWindowLongW")]static extern int GetWindowLong(IntPtr h,int idx);
        public static bool Down(int key){return GetAsyncKeyState(key)<0;}
        static string ClassOf(IntPtr h){
            var b=new StringBuilder(128);GetClassName(h,b,128);return b.ToString();
        }
        IntPtr window,focus;
        uint pid;
        static bool Read(out IntPtr h,out IntPtr edit,out uint process){
            h=GetForegroundWindow();edit=IntPtr.Zero;process=0;
            if(h==IntPtr.Zero)return false;
            uint thread=GetWindowThreadProcessId(h,out process);
            GUITHREADINFO gui=new GUITHREADINFO();gui.size=Marshal.SizeOf(gui);
            if(thread==0||!GetGUIThreadInfo(thread,ref gui)||gui.menu!=IntPtr.Zero)return false;
            edit=gui.focus;
            return edit!=IntPtr.Zero && gui.active==h;
        }
        bool Suitable(){
            string cls=ClassOf(focus);
            if(cls.IndexOf("edit",StringComparison.OrdinalIgnoreCase)>=0 &&
               (GetWindowLong(focus,-16)&(0x20|0x800))!=0)return false; // password or read-only
            try {
                var element=AutomationElement.FocusedElement;
                if(element!=null){
                    if(element.Current.IsPassword)return false;
                    var role=element.Current.ControlType;
                    if(role==ControlType.Button||role==ControlType.MenuItem||role==ControlType.ListItem)return false;
                }
            }catch(ElementNotAvailableException){return false;}
            catch(InvalidOperationException){return false;}
            catch(COMException){return false;}
            return true;
        }
        public bool Capture(){
            try {
                if(!Read(out window,out focus,out pid)||pid==Process.GetCurrentProcess().Id)return false;
                string name;
                using(var p=Process.GetProcessById((int)pid))name=p.ProcessName.ToLowerInvariant();
                switch(name){
                    case "cmd":case "powershell":case "pwsh":case "windowsterminal":
                    case "conhost":case "mintty":case "logonui":case "credentialuibroker":return false;
                }
                return Suitable() && Same();
            } catch(Exception){return false;}
        }
        public bool Same(){
            IntPtr h,e;uint p;
            return Read(out h,out e,out p) && window==h && focus==e && pid==p &&
                   !Down(1) && !Down(2) && !Down(27);
        }
        static INPUT[] Pack(string text) {
            var input=new INPUT[text.Length*2];
            for(int i=0;i<input.Length;i++){
                input[i].type=1;
                input[i].data.key.scan=text[i/2];
                input[i].data.key.flags=(uint)((i%2==0)?4:6); // Unicode key down, then up
            }
            return input;
        }
        internal static bool PacketTest(string text) {
            var events=Pack(text);
            for(int i=0;i<events.Length;i++){
                var k=events[i].data.key;
                if(k.vk!=0 || k.scan!=text[i/2] || k.flags!=(i%2==0?4:6))return false;
            }
            return Marshal.SizeOf(typeof(INPUT))==(IntPtr.Size==8?40:28);
        }
        public bool Partial {get;private set;}
        public bool Insert(string text){
            Partial=false;
            try {
                if(text.Length==0 || text.Length>4096 || !Same() || !Suitable())return false;
                foreach(char c in text)if(char.IsControl(c))return false;
                var events=Pack(text);
                foreach(int key in new int[]{16,17,18,91,92,13,9})if(Down(key))return false;
                if(!Same())return false;
                uint count=SendInput((uint)events.Length,events,Marshal.SizeOf(typeof(INPUT)));
                Partial=count>0 && count!=events.Length;
                return count==events.Length;
            }catch(Exception){return false;}
        }
    }
}
