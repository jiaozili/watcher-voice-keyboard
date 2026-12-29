using System;
using System.IO;
using System.Reflection;
using System.Windows.Forms;
using Microsoft.Win32;

[assembly: AssemblyTitle("Watcher Voice Keyboard")]
[assembly: AssemblyProduct("Watcher Voice Keyboard")]
[assembly: AssemblyVersion("2.1.1.0")]
[assembly: AssemblyFileVersion("2.1.1.0")]

namespace Watcher {
    // The installed app and the installer share one per-user Windows startup entry.
    internal static class LoginStart {
        internal const string Name="WatcherVoiceKeyboard";
        const string Run=@"Software\Microsoft\Windows\CurrentVersion\Run";
        internal const string Argument="--startup";
        internal static string Command(string path){return "\""+path+"\" "+Argument;}
        internal static bool Installed {
            get {
                string path=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                    "Programs","Watcher Voice Keyboard","WatcherVoice.exe");
                return String.Equals(Application.ExecutablePath,path,StringComparison.OrdinalIgnoreCase);
            }
        }
        internal static bool Matches(RegistryKey key,string path){
            return key!=null && String.Equals(key.GetValue(Name) as string,Command(path),StringComparison.OrdinalIgnoreCase);
        }
        internal static void Change(RegistryKey key,string path,bool enable){
            if(key.GetValue(Name)!=null && !Matches(key,path))
                throw new InvalidOperationException("Another application owns the startup entry.");
            if(enable)key.SetValue(Name,Command(path),RegistryValueKind.String);
            else key.DeleteValue(Name,false);
            if(Matches(key,path)!=enable)throw new IOException("Could not save the startup preference.");
        }
        internal static bool Enabled(){
            using(var key=Registry.CurrentUser.OpenSubKey(Run))return Matches(key,Application.ExecutablePath);
        }
        internal static void Set(bool enable){
            if(!Installed)throw new InvalidOperationException();
            using(var key=Registry.CurrentUser.CreateSubKey(Run))Change(key,Application.ExecutablePath,enable);
        }
    }
}
