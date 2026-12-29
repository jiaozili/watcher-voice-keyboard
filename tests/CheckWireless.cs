using System;
using System.Threading;
using System.Diagnostics;

namespace Watcher {
    // With the tray helper closed, exercise only the Wi-Fi heartbeat.
    // This program cannot open a serial port, authorize recording or type.
    internal static class CheckWireless {
        public static int Main(){
            var profile=Pairing.Load();
            if(profile==null){Console.WriteLine("Missing local pairing");return 1;}
            int count=0,mode=0;
            var clock=Stopwatch.StartNew();
            using(var connection=new Wireless(profile)){
                while(!connection.Dead && clock.ElapsedMilliseconds<15000){
                    string frame;
                    while((frame=connection.Next())!=null){
                        if(frame.StartsWith("@VK1\tHELLO\t")){
                            connection.Send("VK1 PING");
                            if(frame=="@VK1\tHELLO\tidle")count++;
                            else count=0;
                        }else if(frame.StartsWith("@VK2\tMODE\t"))mode++;
                    }
                    if(clock.ElapsedMilliseconds>8000 && count>=8 && mode>=8 && connection.Online){
                        Console.WriteLine("PASS Wi-Fi only / TLS client, {0} consecutive idle heartbeats, {1} mode updates / no serial, no speech, no input",count,mode);
                        return 0;
                    }
                    Thread.Sleep(20);
                }
            }
            Console.WriteLine("Wi-Fi heartbeat unavailable");
            return 1;
        }
    }
}
