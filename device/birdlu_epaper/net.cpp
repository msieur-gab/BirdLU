// See net.h.
#include <WiFi.h>
#include <DNSServer.h>
#include <WebServer.h>
#include "net.h"

static DNSServer dns;
static WebServer web(80);
static void (*sayFn)(const String&, uint32_t, String&) = nullptr;
static String boardName;

// The Send page, kept small and plain: the design comes later.
static const char PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>BirdLU</title>
<style>
:root{color-scheme:light dark}
body{font:17px/1.4 system-ui,sans-serif;margin:0;padding:20px 16px;max-width:520px}
h1{font-size:20px;margin:0 0 14px}
textarea{width:100%;box-sizing:border-box;font:inherit;padding:10px;min-height:110px}
button{font:inherit;font-weight:600;padding:12px 22px;margin-top:10px}
#st{margin-top:12px;min-height:1.4em;opacity:.8}
</style></head><body>
<h1 id="name">BirdLU</h1>
<textarea id="t" maxlength="200" placeholder="Type a message for the bird to sing"></textarea>
<button id="go">Sing</button>
<div id="st"></div>
<script>
const $=id=>document.getElementById(id);
$("name").textContent=document.title="%NAME%";
$("go").onclick=async()=>{
  const text=$("t").value.trim(); if(!text) return;
  $("go").disabled=true; $("st").textContent="Sending…";
  try{
    const r=await fetch("/say",{method:"POST",headers:{"Content-Type":"application/x-www-form-urlencoded"},body:"text="+encodeURIComponent(text)+"&t="+Math.floor(Date.now()/1000)});
    $("st").textContent=await r.text();
  }catch(e){ $("st").textContent="The board did not answer."; }
  $("go").disabled=false;
};
</script></body></html>)HTML";

static void page() {
  String p = FPSTR(PAGE);
  p.replace("%NAME%", boardName);
  web.sendHeader("Cache-Control", "no-store");
  web.send(200, "text/html; charset=utf-8", p);
}

static void say() {
  String reply = "No message.";
  if (web.hasArg("text") && web.arg("text").length() && sayFn)
    sayFn(web.arg("text"), web.hasArg("t") ? (uint32_t)strtoul(web.arg("t").c_str(), nullptr, 10) : 0, reply);
  web.send(200, "text/plain; charset=utf-8", reply);
}

// any other address: send the phone to the page (this is what makes the captive portal open)
static void elsewhere() {
  web.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/", true);
  web.send(302, "text/plain", "");
}

void netBegin(const char* ssid, const char* password, void (*onSay)(const String&, uint32_t, String&)) {
  sayFn = onSay;
  boardName = ssid;
  WiFi.mode(WIFI_AP);
  WiFi.softAP(ssid, password);
  delay(100);
  dns.setErrorReplyCode(DNSReplyCode::NoError);
  dns.start(53, "*", WiFi.softAPIP());
  web.on("/", HTTP_GET, page);
  web.on("/say", HTTP_POST, say);
  web.onNotFound(elsewhere);
  web.begin();
  Serial.printf("Wi-Fi %s at %s\n", ssid, WiFi.softAPIP().toString().c_str());
}

void netLoop() {
  dns.processNextRequest();
  web.handleClient();
}
