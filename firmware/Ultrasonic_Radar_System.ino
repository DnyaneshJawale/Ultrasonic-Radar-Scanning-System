#include "arduino_secrets.h"

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <Servo.h>

/* ===== WIFI ===== */
const char* WIFI_SSID = "Dnya*****"; // Credentials 
const char* WIFI_PASS = "123*****"; -


/* ===== PINS ===== */
#define TRIG_PIN  D5
#define ECHO_PIN  D6
#define SERVO_PIN D7

ESP8266WebServer server(80);
Servo radarServo;

/* ===== RADAR STATE ===== */
float angle = 0.0;
bool forwardDir = true;
long distanceCM = -1;

unsigned long lastUpdate = 0;
const unsigned long UPDATE_MS = 18;
const float ANGLE_STEP = 0.6;

/* ===== DISTANCE ===== */
long readDistance() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  long d = pulseIn(ECHO_PIN, HIGH, 30000);
  if (d == 0) return -1;
  return d * 0.034 / 2;
}

/* ===== DASHBOARD ===== */
void handleRoot() {
  server.send(200, "text/html", R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Perception Radar</title>

<style>
:root{
  --bg:#04070f;
  --panel:#050a16;
  --grid:#1c2735;
  --accent:#3fffd8;
  --alert:#ff4b5c;
  --text:#cdefff;
}

html,body{
  margin:0;
  width:100%;
  height:100%;
  background:var(--bg);
  color:var(--text);
  font-family: Inter, Segoe UI, system-ui, Arial;
  overflow:hidden;
}

header{
  position:absolute;
  top:16px;
  left:24px;
  font-size:18px;
  letter-spacing:1px;
  color:var(--accent);
  z-index:10;
}

#hud{
  position:absolute;
  bottom:24px;
  left:24px;
  display:flex;
  gap:28px;
  font-size:14px;
  z-index:10;
}

.metric span{
  color:var(--accent);
  font-weight:600;
}
.alert{
  color:var(--alert);
}

canvas{
  position:absolute;
  inset:0;
}
</style>
</head>

<body>

<header>PERCEPTION RADAR Â· SHORT RANGE MODE</header>

<canvas id="radar"></canvas>

<div id="hud">
  <div class="metric">Angle: <span id="ang">0Â°</span></div>
  <div class="metric">Range: <span id="dist">-- cm</span></div>
  <div class="metric">Status: <span id="state">Scanning</span></div>
</div>

<script>
const canvas = document.getElementById("radar");
const ctx = canvas.getContext("2d");

function resize(){
  canvas.width = window.innerWidth;
  canvas.height = window.innerHeight;
}
window.addEventListener("resize", resize);
resize();

const CX = canvas.width / 2;
const CY = canvas.height;
const MAX_RANGE_CM = 20;

/* Dynamic radius based on screen */
function maxRadius(){
  return Math.min(canvas.width/2, canvas.height) * 0.85;
}

/* Trail buffer */
let trail = [];
const TRAIL = 36;

/* ===== GRID CACHE ===== */
const gridCanvas = document.createElement("canvas");
const g = gridCanvas.getContext("2d");

function buildGrid(){
  gridCanvas.width = canvas.width;
  gridCanvas.height = canvas.height;

  const rMax = maxRadius();
  const cx = canvas.width/2;
  const cy = canvas.height;

  g.clearRect(0,0,gridCanvas.width,gridCanvas.height);
  g.strokeStyle = "rgba(63,255,216,0.12)";
  g.lineWidth = 1;

  // distance rings: 5,10,15,20 cm
  [5,10,15,20].forEach(d=>{
    const r = (d / MAX_RANGE_CM) * rMax;
    g.beginPath();
    g.arc(cx,cy,r,Math.PI,2*Math.PI);
    g.stroke();
    g.fillStyle="rgba(180,255,230,0.5)";
    g.fillText(d+" cm", cx+6, cy-r+14);
  });

  // angle lines
  for(let a=0;a<=180;a+=30){
    let rad=a*Math.PI/180;
    g.beginPath();
    g.moveTo(cx,cy);
    g.lineTo(
      cx + rMax*Math.cos(rad),
      cy - rMax*Math.sin(rad)
    );
    g.stroke();
  }
}
buildGrid();
window.addEventListener("resize", buildGrid);

/* ===== DRAW ===== */
function draw(angle, dist){
  ctx.fillStyle="rgba(4,7,15,0.35)";
  ctx.fillRect(0,0,canvas.width,canvas.height);

  ctx.drawImage(gridCanvas,0,0);

  const rMax = maxRadius();
  const cx = canvas.width/2;
  const cy = canvas.height;

  // afterglow
  for(let i=0;i<trail.length;i++){
    let a=trail[i];
    let alpha=i/trail.length;
    ctx.strokeStyle=`rgba(63,255,216,${alpha*0.25})`;
    ctx.lineWidth=2;
    ctx.beginPath();
    ctx.moveTo(cx,cy);
    ctx.lineTo(
      cx + rMax*Math.cos(a*Math.PI/180),
      cy - rMax*Math.sin(a*Math.PI/180)
    );
    ctx.stroke();
  }

  // sweep
  let rad=angle*Math.PI/180;
  ctx.strokeStyle="rgba(63,255,216,0.9)";
  ctx.lineWidth=3;
  ctx.beginPath();
  ctx.moveTo(cx,cy);
  ctx.lineTo(
    cx + rMax*Math.cos(rad),
    cy - rMax*Math.sin(rad)
  );
  ctx.stroke();

  // detection
  if(dist>0 && dist<=MAX_RANGE_CM){
    const r=(dist/MAX_RANGE_CM)*rMax;
    ctx.fillStyle="rgba(255,75,92,0.9)";
    ctx.beginPath();
    ctx.arc(
      cx + r*Math.cos(rad),
      cy - r*Math.sin(rad),
      7,0,2*Math.PI
    );
    ctx.fill();
    document.getElementById("state").innerText="Target Locked";
    document.getElementById("state").className="alert";
  }else{
    document.getElementById("state").innerText="Scanning";
    document.getElementById("state").className="";
  }

  document.getElementById("ang").innerText=angle.toFixed(1)+"Â°";
  document.getElementById("dist").innerText=dist>0?dist+" cm":"-- cm";
}

/* ===== FETCH DATA ===== */
setInterval(()=>{
  fetch("/data")
    .then(r=>r.json())
    .then(d=>{
      trail.push(d.angle);
      if(trail.length>TRAIL) trail.shift();
      draw(d.angle,d.dist);
    });
},70);
</script>

</body>
</html>
)rawliteral");
}

/* ===== DATA ===== */
void handleData(){
  String json="{\"angle\":"+String(angle,1)+",\"dist\":"+String(distanceCM)+"}";
  server.send(200,"application/json",json);
}

/* ===== SETUP ===== */
void setup(){
  pinMode(TRIG_PIN,OUTPUT);
  pinMode(ECHO_PIN,INPUT);

  radarServo.attach(SERVO_PIN);
  radarServo.write(0);

  WiFi.begin(WIFI_SSID,WIFI_PASS);
  while(WiFi.status()!=WL_CONNECTED){
    delay(300);
  }

  server.on("/",handleRoot);
  server.on("/data",handleData);
  server.begin();
}

/* ===== LOOP ===== */
void loop(){
  server.handleClient();

  unsigned long now=millis();
  if(now-lastUpdate>=UPDATE_MS){
    lastUpdate=now;

    radarServo.write(angle);
    distanceCM=readDistance();

    if(forwardDir) angle+=ANGLE_STEP;
    else angle-=ANGLE_STEP;

    if(angle>=180){angle=180;forwardDir=false;}
    if(angle<=0){angle=0;forwardDir=true;}
  }
}
