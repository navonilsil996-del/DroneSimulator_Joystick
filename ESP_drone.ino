#include <WiFi.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <BleGamepad.h>

BleGamepad bleGamepad("ESP32 Drone Controller", "DIY Maker", 100);
WebServer server(80);
WebSocketsServer webSocket = WebSocketsServer(81);

const char* ssid = "ESP32_Drone";
const char* password = "password123";

// --- FLIGHT ENGINE CONSTANTS ---
float lerpFactor = 0.22; 
float targetT = -127, targetY = 0, targetP = 0, targetR = 0;
float curT = -127, curY = 0, curP = 0, curR = 0;

const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
    <meta name="viewport" content="width=device-width, initial-scale=1.0, maximum-scale=1.0, user-scalable=no">
    <style>
        body { margin: 0; background: #000; color: #0f8; font-family: monospace; height: 100vh; display: flex; justify-content: space-around; align-items: center; overflow: hidden; touch-action: none; }
        .dial { width: 260px; height: 260px; background: #111; border: 2px solid #333; border-radius: 50%; position: relative; display: flex; align-items: center; justify-content: center; }
        .stick { width: 80px; height: 80px; background: #222; border-radius: 50%; border: 2px solid #444; position: absolute; z-index: 10; pointer-events: none; }
        .active { border-color: #0f8; box-shadow: 0 0 20px #0f84; }
        .btns { display: flex; flex-direction: column; gap: 20px; }
        .b { width: 120px; height: 80px; border-radius: 10px; border: 2px solid #222; color: #444; background: #050505; font-weight: bold; }
        .on { color: #0f8; border-color: #0f8; background: #0a1a0a; }
    </style>
</head>
<body>
    <div class="dial" id="lz"><div class="stick" id="ls" style="transform: translateY(110px);"></div></div>
    <div class="btns">
        <button class="b" id="ab" onclick="t(1)">DISARMED</button>
        <button class="b" id="mb" onclick="t(2)">LEVEL</button>
    </div>
    <div class="dial" id="rz"><div class="stick" id="rs"></div></div>

    <script>
        var ws = new WebSocket('ws://' + location.hostname + ':81/', ['arduino']);
        let s = {t:-127, y:0, p:0, r:0, a:0, m:0};

        function t(n) {
            if(n==1) s.a=s.a?0:1; else s.m=s.m?0:1;
            document.getElementById(n==1?'ab':'mb').className = (n==1?s.a:s.m) ? "b on" : "b";
            document.getElementById(n==1?'ab':'mb').innerHTML = n==1?(s.a?"ARMED":"DISARMED"):(s.m?"ACRO":"LEVEL");
            ws.send("B,"+n+","+(n==1?s.a:s.m));
        }

        function m(e, zid, sid, isL) {
            e.preventDefault();
            let tc = e.targetTouches[0];
            let r = document.getElementById(zid).getBoundingClientRect();
            let x = tc.clientX - (r.left + r.width/2);
            let y = tc.clientY - (r.top + r.height/2);
            let lim = 110;
            let d = Math.min(lim, Math.sqrt(x*x + y*y));
            let ang = Math.atan2(y, x);
            let fx = d * Math.cos(ang);
            let fy = d * Math.sin(ang);

            document.getElementById(sid).style.transform = `translate(${fx}px, ${fy}px)`;
            document.getElementById(sid).classList.add('active');

            let vx = Math.round((fx/lim)*127);
            let vy = Math.round((fy/lim)*-127);

            if(isL) { s.y=vx; s.t=vy; } else { s.r=vx; s.p=vy; }
            ws.send("A,"+s.t+","+s.y+","+s.p+","+s.r);
        }

        function rst(sid, isL) {
            document.getElementById(sid).classList.remove('active');
            if(!isL) { s.p=0; s.r=0; document.getElementById(sid).style.transform=`translate(0,0)`; }
            else { s.y=0; document.getElementById(sid).style.transform=`translate(0,${-(s.t/127)*110}px)`; }
            ws.send("A,"+s.t+","+s.y+","+s.p+","+s.r);
        }

        document.getElementById('lz').ontouchmove = (e) => m(e, 'lz', 'ls', true);
        document.getElementById('lz').ontouchend = (e) => rst('ls', true);
        document.getElementById('rz').ontouchmove = (e) => m(e, 'rz', 'rs', false);
        document.getElementById('rz').ontouchend = (e) => rst('rs', false);
    </script>
</body>
</html>
)rawliteral";

void webSocketEvent(uint8_t num, WStype_t type, uint8_t * payload, size_t length) {
  if (type == WStype_TEXT) {
    String data = (char*)payload;
    if (data.startsWith("B")) {
      int b = data.substring(2,3).toInt();
      int st = data.substring(4).toInt();
      if(st==1) bleGamepad.press(b==1?BUTTON_1:BUTTON_2);
      else bleGamepad.release(b==1?BUTTON_1:BUTTON_2);
    } 
    else if (data.startsWith("A")) {
      // THE "GOLD STANDARD" PARSER: Finds commas, ignores string length
      int vals[4];
      int count = 0;
      int start = 2; 
      for (int i = 2; i <= data.length(); i++) {
        if (data[i] == ',' || i == data.length()) {
          vals[count++] = data.substring(start, i).toInt();
          start = i + 1;
        }
      }
      targetT = vals[0]; targetY = vals[1]; targetP = vals[2]; targetR = vals[3];
    }
  }
}

void setup() {
  WiFi.softAP(ssid, password);
  bleGamepad.begin();
  server.on("/", []() { server.send(200, "text/html", index_html); });
  server.begin();
  webSocket.begin();
  webSocket.onEvent(webSocketEvent);
}

void loop() {
  webSocket.loop();
  server.handleClient();
  if (bleGamepad.isConnected()) {
    // Symmetrical smoothing for all axes
    curT += (targetT - curT) * lerpFactor;
    curY += (targetY - curY) * lerpFactor;
    curP += (targetP - curP) * lerpFactor;
    curR += (targetR - curR) * lerpFactor;

    bleGamepad.setAxes(
      map(curR, -127, 127, 0, 32767), 
      map(curP, -127, 127, 0, 32767), 
      map(curY, -127, 127, 0, 32767), 
      map(curT, -127, 127, 0, 32767), 
      0, 0, DPAD_CENTERED
    );
  }
  delay(5);
}