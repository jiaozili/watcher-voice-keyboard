using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO.Ports;
using System.Text;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows.Forms;

namespace Watcher {
    internal sealed partial class Helper {
        bool configuring;
        string configId;
        TaskCompletionSource<Dictionary<string,object>> pending;
        static readonly JavaScriptSerializer Json=new JavaScriptSerializer{MaxJsonLength=8192,RecursionLimit=8};

        // The pairing protocol is ASCII. Escape non-ASCII characters in the
        // JSON envelope, including surrogate pairs, without changing credentials.
        internal static string ConfigLine(string id,string operation,object values){
            var cmd=new Dictionary<string,object>{{"id",id},{"op","config."+operation}};
            if(values!=null)cmd["values"]=values;
            var result=new StringBuilder();
            foreach(char c in Json.Serialize(cmd)){
                if(c>126)result.Append("\\u"+((int)c).ToString("x4"));
                else result.Append(c);
            }
            return result.ToString();
        }
        internal static bool ValidWifi(string name,string password){
            int length=Encoding.UTF8.GetByteCount(password);
            return name.Length>0 && Encoding.UTF8.GetByteCount(name)<=32 &&
                (length==0 || (length>=8 && length<=63)) &&
                name.IndexOf('\0')<0 && password.IndexOf('\0')<0;
        }
        void ConfigReply(string line){
            if(pending==null)return;
            try{
                var reply=Json.Deserialize<Dictionary<string,object>>(line);
                object id;
                if(reply!=null && reply.TryGetValue("id",out id) && (string)id==configId){
                    var request=pending;
                    card.BeginInvoke((Action)delegate{request.TrySetResult(reply);});
                }
            }catch(ArgumentException){}catch(InvalidOperationException){}
        }
        async Task<Dictionary<string,object>> ConfigRequest(SerialPort port,string op,object values=null){
            if(port==null || port!=serial || !version21 || !port.IsOpen || session.Active)
                throw new InvalidOperationException();
            configId=Guid.NewGuid().ToString("N");
            pending=new TaskCompletionSource<Dictionary<string,object>>();
            try{
                port.WriteLine(ConfigLine(configId,op,values));
                var work=pending.Task;
                if(await Task.WhenAny(work,Task.Delay(4500))!=work)throw new TimeoutException();
                var reply=await work;
                if(port!=serial || !Object.Equals(reply["ok"],true))throw new InvalidOperationException();
                return reply;
            }finally{pending=null;configId=null;}
        }
        async void ConfigureWifi(){
            if(configuring)return;
            var port=serial;
            if(port==null || !version21 || session.Active || paused){
                MessageBox.Show(Pick("请接好底部 USB 数据线，恢复输入并结束录音。","Connect the bottom USB cable, resume input and finish recording first."),"Watcher Wi-Fi");
                return;
            }
            configuring=true;
            try{
                using(var window=new Form{Text="Watcher Wi-Fi",ClientSize=new Size(388,257),
                    StartPosition=FormStartPosition.CenterScreen,FormBorderStyle=FormBorderStyle.FixedDialog,
                    MaximizeBox=false,MinimizeBox=false,Font=new Font("Microsoft YaHei UI",10),AutoScaleMode=AutoScaleMode.Dpi}){
                    var ssid=new TextBox{Left=22,Top=44,Width=342,MaxLength=32};
                    var password=new TextBox{Left=22,Top=112,Width=342,UseSystemPasswordChar=true,MaxLength=63};
                    var save=new Button{Left=169,Top=202,Width=195,Height=35,Text=Pick("保存并重启 Watcher","Save and restart Watcher")};
                    var cancel=new Button{Left=22,Top=202,Width=100,Height=35,Text=Pick("取消","Cancel"),DialogResult=DialogResult.Cancel};
                    window.Controls.AddRange(new Control[]{
                        new Label{Left=22,Top=16,Width=344,Text=Pick("2.4 GHz 网络名称","2.4 GHz network name")},ssid,
                        new Label{Left=22,Top=84,Width=344,Text=Pick("Wi-Fi 密码","Wi-Fi password")},password,
                        new Label{Left=22,Top=151,Width=345,Height=46,Text=Pick("通过 USB 保存到 Watcher。开放网络可留空密码。","Saved to Watcher over USB. Leave the password blank only for an open network.")},save,cancel});
                    window.AcceptButton=save;window.CancelButton=cancel;
                    save.Click+=delegate{
                        if(ValidWifi(ssid.Text,password.Text))window.DialogResult=DialogResult.OK;
                        else MessageBox.Show(window,Pick("名称限 1–32 字节，密码限 8–63 字节。","Use 1–32 bytes for the name and 8–63 for the password."),"Wi-Fi");
                    };
                    if(window.ShowDialog()!=DialogResult.OK)return;
                    var info=await ConfigRequest(port,"info");
                    if(!Object.Equals(info["app_id"],"sensecap-watcher.voicekeyboard") ||
                       !Object.Equals(info["protocol"],"serial-json-v2") || Convert.ToInt32(info["schema_version"])!=1)
                        throw new InvalidOperationException();
                    var response=await ConfigRequest(port,"set",new {wifi_ssid=ssid.Text,wifi_password=password.Text});
                    password.Clear();
                    if(!Object.Equals(response["saved"],true))throw new InvalidOperationException();
                    port.WriteLine("VK3 RESTART");
                    View("status",Pick("设置已保存，正在重新连接","Settings saved. Reconnecting…"));
                }
            }catch(Exception){
                if(!closing)View("error",Pick("未确认网络设置，请检查 USB 和设备状态","Settings not confirmed. Check USB and Watcher."));
            }finally{configuring=false;}
        }
    }
}
