#include "webServer8266.h"

#if defined(ESP8266) && defined(ZWEBUI8266)

// 这些 C++ 头必须先于 ESP8266WiFi.h 引入：
// ESP8266WiFi.h 里有 extern "C" 包着 <wl_definitions.h>，若把 <algorithm>/<functional>
// 等模板头拖进去会报 "template with C linkage"。
#  include <Arduino.h>
#  include <algorithm>
#  include <functional>
#  include <memory>

#  include <ESP8266WebServer.h>
#  include <ESP8266WiFi.h>
#  include <Updater.h>

extern volatile unsigned long g_rcIsrCount;
extern volatile unsigned long g_rcDecodeCount;

// 由 gatewayRF.cpp 提供
extern bool webSendRF(unsigned long value, int protocol, int pulseLength, int bits);
// 由 main.cpp 提供
extern bool webGetConfig(String& out);
extern bool webSetConfig(const String& in);
extern String buildHelpJson();

ESP8266WebServer httpServer(80);

// 页面全部放在 flash 里，运行时不在堆上拼字符串。
// 动态数据由浏览器端 fetch('/api/status') 拉取。
static const char PAGE_INDEX[] PROGMEM = R"HTML(
<!doctype html><html><head><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1">
<title>ESP8266 RF 网关</title>
<style>
body{font-family:-apple-system,Segoe UI,sans-serif;margin:0;padding:16px;background:#f5f6f8;color:#222}
h1{font-size:18px;margin:0 0 14px}
.c{background:#fff;border-radius:10px;padding:14px;margin-bottom:12px;box-shadow:0 1px 3px rgba(0,0,0,.08)}
.c b{display:block;margin-bottom:8px}
table{width:100%;border-collapse:collapse;font-size:13px}
td{padding:6px 0;border-bottom:1px solid #eee}
td:first-child{color:#666;width:42%}
input{width:100%;padding:9px;margin:4px 0 10px;border:1px solid #ccc;border-radius:8px;font-size:14px;box-sizing:border-box}
button{padding:10px 16px;border-radius:8px;background:#2563eb;color:#fff;border:0;font-size:14px}
#s{font-size:12px;color:#666;margin-top:8px}
</style></head><body>
<h1>ESP8266 射频网关</h1>
<div class=c><b>设备状态</b><table id=t><tr><td>加载中…</td><td></td></tr></table></div>
<div class=c><a href=/config>⚙ 网关配置（MQTT / 主题）</a><br><a href=/help>🔧 接线与维修帮助</a></div>
<div class=c><b>直接发码</b>
<form onsubmit="return send()">
value<input id=v value="12148132">
protocol<input id=p value="1">
pulselength<input id=pl value="350">
bits<input id=b value="24">
<button>发送</button>
</form><div id=s></div></div>
<div class=c><b>固件升级</b>
<form method=post action=/update enctype=multipart/form-data>
<input type=file name=update accept=.bin><button>上传并重启</button></form></div>
<script>
function row(k,v){return '<tr><td>'+k+'</td><td>'+v+'</td></tr>'}
function load(){
 fetch('/api/status').then(r=>r.json()).then(d=>{
  document.getElementById('t').innerHTML=
   row('IP',d.ip)+row('MAC',d.mac)+row('WiFi',d.ssid+' / '+d.rssi+' dBm')+
   row('运行时长',d.uptime+' 秒')+row('空闲内存',d.heap+' 字节')+
   row('复位原因',d.reset)+row('RF 中断',d.rfIsr)+row('RF 解码',d.rfDecoded);
 }).catch(e=>{document.getElementById('t').innerHTML=row('读取失败',e)})
}
function send(){
 var u='/rf/send?v='+encodeURIComponent(v.value)+'&p='+p.value+'&pl='+pl.value+'&b='+b.value;
 fetch(u).then(r=>r.json()).then(d=>{s.textContent='已发送 '+d.value+' (protocol '+d.protocol+')'})
  .catch(e=>{s.textContent='发送失败'});
 return false;
}
load();setInterval(load,5000);
</script></body></html>
)HTML";

static void handleRoot() {
  httpServer.sendHeader("Connection", "close");
  httpServer.send_P(200, "text/html; charset=utf-8", PAGE_INDEX);
}

String stateMeasures();

static void handleSys() {
  String out = stateMeasures();
  httpServer.sendHeader("Connection", "close");
  httpServer.send(200, "application/json", out);
}

static void handleStatus() {
  char buf[320];
  snprintf(buf, sizeof(buf),
           "{\"ip\":\"%s\",\"mac\":\"%s\",\"ssid\":\"%s\",\"rssi\":%d,\"uptime\":%lu,"
           "\"heap\":%u,\"reset\":\"%s\",\"rfIsr\":%lu,\"rfDecoded\":%lu}",
           WiFi.localIP().toString().c_str(), WiFi.macAddress().c_str(), WiFi.SSID().c_str(),
           (int)WiFi.RSSI(), (unsigned long)(millis() / 1000), (unsigned int)ESP.getFreeHeap(),
           ESP.getResetReason().c_str(), (unsigned long)g_rcIsrCount, (unsigned long)g_rcDecodeCount);
  httpServer.sendHeader("Connection", "close");
  httpServer.send(200, "application/json", buf);
}

static void handleRfSend() {
  if (!httpServer.hasArg("v")) {
    httpServer.send(400, "text/plain", "missing v");
    return;
  }
  unsigned long v = strtoul(httpServer.arg("v").c_str(), nullptr, 10);
  int p = httpServer.hasArg("p") ? httpServer.arg("p").toInt() : 1;
  int pl = httpServer.hasArg("pl") ? httpServer.arg("pl").toInt() : 350;
  int b = httpServer.hasArg("b") ? httpServer.arg("b").toInt() : 24;
  webSendRF(v, p, pl, b);
  char buf[128];
  snprintf(buf, sizeof(buf), "{\"sent\":true,\"value\":%lu,\"protocol\":%d,\"pulselength\":%d,\"bits\":%d}",
           v, p, pl, b);
  httpServer.sendHeader("Connection", "close");
  httpServer.send(200, "application/json", buf);
}

static const char PAGE_CONFIG[] PROGMEM = R"HTML(
<!doctype html><html><head><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1"><title>网关配置</title>
<style>
body{font-family:-apple-system,Segoe UI,sans-serif;margin:0;padding:16px;background:#f5f6f8;color:#222}
h1{font-size:18px;margin:0 0 14px}
.c{background:#fff;border-radius:10px;padding:14px;margin-bottom:12px;box-shadow:0 1px 3px rgba(0,0,0,.08)}
.c b{display:block;margin-bottom:10px}
label{display:block;font-size:12px;color:#666;margin-top:8px}
input{width:100%;padding:9px;margin-top:3px;border:1px solid #ccc;border-radius:8px;font-size:14px;box-sizing:border-box}
button{padding:11px 18px;border-radius:8px;background:#2563eb;color:#fff;border:0;font-size:14px;margin-top:14px}
a{font-size:14px}#s{font-size:13px;margin-top:10px;color:#0a7}
</style></head><body>
<h1>网关配置</h1>
<a href=/>← 返回状态页</a>
<div class=c><b>MQTT</b>
<label>服务器</label><input id=mqtt_server>
<label>端口</label><input id=mqtt_port>
<label>用户名</label><input id=mqtt_user>
<label>密码（留空表示不修改）</label><input id=mqtt_pass type=password placeholder="已设置，留空保持不变">
</div>
<div class=c><b>主题</b>
<label>主题前缀</label><input id=mqtt_topic>
<label>网关名</label><input id=gateway_name>
</div>
<div class=c><button onclick=save()>保存并重连 MQTT</button><div id=s></div></div>
<script>
var F=['mqtt_server','mqtt_port','mqtt_user','mqtt_topic','gateway_name'];
function load(){fetch('/api/config').then(r=>r.json()).then(d=>{
 for(var i=0;i<F.length;i++){var e=document.getElementById(F[i]); if(e) e.value=d[F[i]]||'';}
 document.getElementById('s').textContent=d.mqtt_pass_set?'密码已设置（留空不修改）':'';
})}
function save(){
 var o={};
 for(var i=0;i<F.length;i++){o[F[i]]=document.getElementById(F[i]).value;}
 var p=document.getElementById('mqtt_pass').value;
 if(p) o.mqtt_pass=p;
 fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(o)})
 .then(r=>r.text()).then(t=>{document.getElementById('s').textContent='已保存：'+t;})
 .catch(e=>{document.getElementById('s').textContent='保存失败';});
}
load();
</script></body></html>
)HTML";

static void handleConfigPage() {
  httpServer.sendHeader("Connection", "close");
  httpServer.send_P(200, "text/html; charset=utf-8", PAGE_CONFIG);
}

static void handleConfigGet() {
  String s;
  webGetConfig(s);
  httpServer.sendHeader("Connection", "close");
  httpServer.send(200, "application/json", s);
}

static void handleConfigPost() {
  bool ok = webSetConfig(httpServer.arg("plain"));
  httpServer.sendHeader("Connection", "close");
  if (ok)
    httpServer.send(200, "text/plain", "ok");
  else
    httpServer.send(400, "text/plain", "bad json");
}

static const char PAGE_HELP[] PROGMEM = R"HTML(
<!doctype html><html><head><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1"><title>接线与维修帮助</title>
<style>
body{font-family:-apple-system,Segoe UI,sans-serif;margin:0;padding:16px;background:#f5f6f8;color:#222}
h1{font-size:18px;margin:0 0 6px}
.sub{font-size:12px;color:#666;margin-bottom:12px}
.c{background:#fff;border-radius:10px;padding:14px;margin-bottom:12px;box-shadow:0 1px 3px rgba(0,0,0,.08)}
.c b{display:block;margin-bottom:8px}
table{width:100%;border-collapse:collapse;font-size:13px}
td{padding:6px 0;border-bottom:1px solid #eee;vertical-align:top}
td:first-child{color:#666;width:34%;word-break:break-word}
ul{margin:0;padding-left:18px;font-size:13px;line-height:1.7}
a{font-size:14px}
</style></head><body>
<h1>接线与维修帮助</h1>
<div class=sub id=hd>加载中…</div>
<a href=/>← 返回状态页</a>
<div class=c><b>硬件与引脚</b><table id=hw></table></div>
<div class=c><b>维护入口与恢复</b><table id=mt></table></div>
<div class=c><b>错误码</b><table id=er></table></div>
<div class=c><b>故障排查</b><ul id=ts></ul></div>
<div class=c><b>MQTT 主题</b><table id=tp></table></div>
<div class=c><b>说明</b><ul id=nt></ul></div>
<script>
function esc(s){return String(s).replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;')}
function rows(el,obj){var h='';for(var k in obj){h+='<tr><td>'+esc(k)+'</td><td>'+esc(obj[k])+'</td></tr>'}document.getElementById(el).innerHTML=h}
function list(el,arr){var h='';for(var i=0;i<arr.length;i++){h+='<li>'+esc(arr[i])+'</li>'}document.getElementById(el).innerHTML=h}
fetch('/api/help').then(r=>r.json()).then(d=>{
 document.getElementById('hd').textContent=(d.device||'')+' · '+d.firmware+' · '+(d.prefix||'');
 var hw=Object.assign({},d.hardware.pins||{});
 hw['板子']=d.hardware.board;
 hw['供电']=d.hardware.power;
 hw['空闲引脚']=(d.hardware.free_pins||[]).join(', ');
 hw['编译环境']=d.build?d.build.env:'';
 rows('hw',hw);
 rows('mt',d.maintenance||{});
 var er={};for(var i=0;i<(d.errors||[]).length;i++)er[d.errors[i].code]=d.errors[i].desc;
 rows('er',er);
 rows('tp',d.topics||{});
 list('ts',d.troubleshooting||[]);
 list('nt',d.notes||[]);
}).catch(e=>{document.getElementById('hd').textContent='读取失败：'+e});
</script></body></html>
)HTML";

static void handleHelpPage() {
  httpServer.sendHeader("Connection", "close");
  httpServer.send_P(200, "text/html; charset=utf-8", PAGE_HELP);
}

static void handleApiHelp() {
  String out = buildHelpJson();
  httpServer.sendHeader("Connection", "close");
  httpServer.send(200, "application/json", out);
}

static const char PAGE_UPDATE[] PROGMEM = R"HTML(
<!doctype html><html><head><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1"><title>固件升级</title>
<style>body{font-family:-apple-system,Segoe UI,sans-serif;padding:16px;background:#f5f6f8}
.c{background:#fff;border-radius:10px;padding:14px}input{margin:8px 0}
button{padding:10px 16px;border-radius:8px;background:#2563eb;color:#fff;border:0}</style></head><body>
<div class=c><b>固件升级</b>
<form method=post action=/update enctype=multipart/form-data>
<input type=file name=update accept=.bin><br><button>上传并重启</button></form></div>
</body></html>
)HTML";

static void handleUpdateForm() {
  httpServer.sendHeader("Connection", "close");
  httpServer.send_P(200, "text/html; charset=utf-8", PAGE_UPDATE);
}

static void handleUpdateUpload() {
  HTTPUpload& up = httpServer.upload();
  if (up.status == UPLOAD_FILE_START) {
    uint32_t maxSketch = (ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000;
    if (!Update.begin(maxSketch)) {
      Update.printError(Serial);
    }
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (Update.write(up.buf, up.currentSize) != up.currentSize) {
      Update.printError(Serial);
    }
  } else if (up.status == UPLOAD_FILE_END) {
    if (Update.end(true)) {
      Serial.printf("[WEB] OTA ok, %u bytes\n", up.totalSize);
    } else {
      Update.printError(Serial);
    }
  }
}

static void handleUpdateDone() {
  bool ok = !Update.hasError();
  httpServer.sendHeader("Connection", "close");
  httpServer.send(200, "text/plain", ok ? "固件已写入，设备即将重启" : "升级失败");
  if (ok) {
    delay(800);
    ESP.restart();
  }
}

void setupWebServer8266() {
  httpServer.on("/", handleRoot);
  httpServer.on("/api/status", handleStatus);
  httpServer.on("/api/sys", handleSys);
  httpServer.on("/api/config", HTTP_GET, handleConfigGet);
  httpServer.on("/api/config", HTTP_POST, handleConfigPost);
  httpServer.on("/config", handleConfigPage);
  httpServer.on("/help", handleHelpPage);
  httpServer.on("/api/help", handleApiHelp);
  httpServer.on("/rf/send", handleRfSend);
  httpServer.on("/update", HTTP_GET, handleUpdateForm);
  httpServer.on("/update", HTTP_POST, handleUpdateDone, handleUpdateUpload);
  httpServer.begin();
}

void loopWebServer8266() { httpServer.handleClient(); }

#endif
