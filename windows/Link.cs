using System;
using System.Collections.Concurrent;
using System.Diagnostics;
using System.IO;
using System.Net;
using System.Net.Security;
using System.Net.Sockets;
using System.Security.Authentication;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;
using System.Text;
using System.Threading;
namespace Watcher {
    internal sealed class Pairing {
        public string Ip,Pin,Token;
        static readonly string location=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"WatcherVoice","paired.dat");
        static readonly byte[] scope=Encoding.ASCII.GetBytes("Watcher Voice 2 / local pairing");
        public static string Hex(byte[] a){return BitConverter.ToString(a).Replace("-","").ToLowerInvariant();}
        public static bool Local(string s){
            IPAddress ip;
            if(!IPAddress.TryParse(s,out ip)||ip.AddressFamily!=AddressFamily.InterNetwork)return false;
            byte[] b=ip.GetAddressBytes();
            return b[0]==10||(b[0]==192 && b[1]==168)||(b[0]==172 && b[1]>=16 && b[1]<32);
        }
        public bool Matches(X509Certificate cert){
            if(cert==null)return false;
            using(var sha=SHA256.Create())using(var x=new X509Certificate2(cert)){
                return Hex(sha.ComputeHash(x.RawData))==Pin && x.NotBefore<=DateTime.Now && x.NotAfter>DateTime.Now;
            }
        }
        // The Watcher's TLS library accepts a standalone RFC 5915 ECPrivateKey.
        // The .NET Framework CNG PKCS#8 export varies by Windows version.
        static byte[] P256Der(ECDsaCng ec){
            var p=ec.ExportParameters(true);
            try{
                if(p.D.Length!=32 || p.Q.X.Length!=32 || p.Q.Y.Length!=32)
                    throw new CryptographicException();
                byte[] encoded=new byte[121];
                // SEQUENCE, version 1, OCTET STRING, named curve prime256v1,
                // public key as an uncompressed point inside a BIT STRING.
                byte[] header={0x30,0x77,0x02,0x01,0x01,0x04,0x20};
                byte[] curve={0xa0,0x0a,0x06,0x08,0x2a,0x86,0x48,0xce,0x3d,0x03,0x01,0x07,
                              0xa1,0x44,0x03,0x42,0x00,0x04};
                header.CopyTo(encoded,0);p.D.CopyTo(encoded,7);
                curve.CopyTo(encoded,39);p.Q.X.CopyTo(encoded,57);p.Q.Y.CopyTo(encoded,89);
                return encoded;
            }finally{Array.Clear(p.D,0,p.D.Length);}
        }
        // The private key crosses only the physical USB cable. The PC keeps
        // the public certificate fingerprint and an app-specific token in DPAPI.
        public static Pairing Create(string ip,out string command){
            var p=new Pairing{Ip=ip};
            var bytes=new byte[32];
            using(var rng=RandomNumberGenerator.Create())rng.GetBytes(bytes);
            p.Token=Hex(bytes);Array.Clear(bytes,0,bytes.Length);
            var policy=new CngKeyCreationParameters{ExportPolicy=CngExportPolicies.AllowPlaintextExport};
            using(var key=CngKey.Create(CngAlgorithm.ECDsaP256,null,policy))
            using(var ec=new ECDsaCng(key))
            using(var digest=SHA256.Create()){
                var req=new CertificateRequest("CN=Watcher Voice",ec,HashAlgorithmName.SHA256);
                req.CertificateExtensions.Add(new X509BasicConstraintsExtension(false,false,0,true));
                req.CertificateExtensions.Add(new X509KeyUsageExtension(X509KeyUsageFlags.DigitalSignature,true));
                req.CertificateExtensions.Add(new X509EnhancedKeyUsageExtension(
                    new OidCollection{new Oid("1.3.6.1.5.5.7.3.1")},false));
                using(var cert=req.CreateSelfSigned(DateTimeOffset.Now.AddDays(-1),DateTimeOffset.Now.AddYears(5))){
                    p.Pin=Hex(digest.ComputeHash(cert.RawData));
                    byte[] der=P256Der(ec);
                    try{command="VK2 SET "+p.Token+" "+Hex(cert.RawData)+" "+Hex(der);}
                    finally{Array.Clear(der,0,der.Length);}
                }
            }
            return p;
        }
        public void Save(bool pending=false){
            Directory.CreateDirectory(Path.GetDirectoryName(location));
            byte[] plain=Encoding.ASCII.GetBytes(Ip+"\n"+Pin+"\n"+Token);
            try{File.WriteAllBytes(pending?location+".pending":location,ProtectedData.Protect(plain,scope,DataProtectionScope.CurrentUser));}
            finally{Array.Clear(plain,0,plain.Length);}
        }
        public static Pairing Confirm(string pin){
            var staged=Load(true);
            if(staged==null || staged.Pin!=pin)return null;
            staged.Save();File.Delete(location+".pending");return staged;
        }
        public static Pairing Load(bool pending=false){
            try{
                byte[] plain=ProtectedData.Unprotect(File.ReadAllBytes(pending?location+".pending":location),scope,DataProtectionScope.CurrentUser);
                string[] f=Encoding.ASCII.GetString(plain).Split('\n');Array.Clear(plain,0,plain.Length);
                if(f.Length==3 && Local(f[0]) && f[1].Length==64 && f[2].Length==64)
                    return new Pairing{Ip=f[0],Pin=f[1],Token=f[2]};
            }catch(Exception){}
            return null;
        }
    }

    // One background reader. The UI thread remains the sole owner of dictation.
    internal sealed class Wireless : IDisposable {
        sealed class Frame { public long time; public string line; }
        readonly ConcurrentQueue<Frame> queue=new ConcurrentQueue<Frame>();
        readonly Stopwatch clock=Stopwatch.StartNew();
        readonly TcpClient client=new TcpClient(AddressFamily.InterNetwork);
        volatile SslStream stream;
        volatile bool online,dead;
        public bool Online{get{return online&&!dead;}}
        public bool Dead{get{return dead;}}
        public readonly string Ip;
        public Wireless(Pairing p) {
            Ip=p.Ip;
            ThreadPool.QueueUserWorkItem(delegate{Run(p);});
        }
        public string Next(){
            Frame f;
            if(!queue.TryDequeue(out f))return null;
            if(clock.ElapsedMilliseconds-f.time>2400){Dispose();return null;}
            return f.line;
        }
        public void Send(string s){
            if(!Online)return;
            try{Write(s);}catch(Exception){Dispose();}
        }
        void Write(string s){
            var b=Encoding.ASCII.GetBytes(s+"\n");stream.Write(b,0,b.Length);
        }
        void Run(Pairing p){
            try{
                if(!Pairing.Local(Ip))return;
                var op=client.BeginConnect(IPAddress.Parse(Ip),38271,null,null);
                using(var wait=op.AsyncWaitHandle){if(!wait.WaitOne(2300))return;}
                client.EndConnect(op);client.NoDelay=true;client.ReceiveTimeout=5500;client.SendTimeout=1500;
                using(var tls=new SslStream(client.GetStream(),false,
                    delegate(object sender,X509Certificate cert,X509Chain chain,SslPolicyErrors errors){return p.Matches(cert);})){
                    stream=tls;tls.ReadTimeout=5200;tls.WriteTimeout=1000;
                    tls.AuthenticateAsClient("watcher-voice",null,SslProtocols.Tls12,false);
                    if(!tls.IsEncrypted||dead)return;
                    Write("VK2 AUTH "+p.Token);
                    byte[] data=new byte[2048];
                    var pending=new StringBuilder();
                    while(!dead){
                        int n=tls.Read(data,0,data.Length);
                        if(n<=0)return;
                        for(int i=0;i<n;i++){
                            char c=(char)data[i];
                            if(c=='\n'){
                                string line=pending.ToString();pending.Length=0;
                                if(!online){
                                    if(line!="@VK2\tOK")return;
                                    online=true;
                                }else{
                                    if(queue.Count>=90)return;
                                    queue.Enqueue(new Frame{time=clock.ElapsedMilliseconds,line=line});
                                }
                            }else if(c!='\r'){
                                if(pending.Length>=15000||c>=128)return;
                                pending.Append(c);
                            }
                        }
                    }
                }
            }catch(Exception){}finally{Dispose();}
        }
        public void Dispose(){dead=true;online=false;try{client.Close();}catch(Exception){}}
    }
}
