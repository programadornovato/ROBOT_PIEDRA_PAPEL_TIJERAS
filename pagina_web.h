// =====================================================================
// RETOBOT AI - Aplicacion web (servida por la propia ESP32-CAM)
// Piedra, papel o tijera contra la inteligencia artificial.
// =====================================================================
#pragma once

static const char PAGINA_HTML[] = R"rawliteral(<!DOCTYPE html>
<html lang="es">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>RETOBOT AI</title>
<style>
:root{--negro:#07060d;--panel:#100e1a;--borde:#262140;--acento:#a78bfa;--verde:#3ddc97;--rojo:#ff4d6d;--amarillo:#ffd21f;--texto:#ece9ff;--gris:#8a84a8}
*{box-sizing:border-box}
body{margin:0;background:var(--negro);color:var(--texto);font-family:system-ui,Segoe UI,Roboto,sans-serif}
header{padding:18px 16px 10px;text-align:center;border-bottom:1px solid var(--borde)}
h1{margin:0;font-size:2rem;letter-spacing:.18em;color:var(--acento);text-shadow:0 0 10px var(--acento),0 0 24px rgba(167,139,250,.4)}
h1 span{color:var(--amarillo);text-shadow:0 0 10px var(--amarillo)}
.sub{margin:4px 0 0;font-size:.95rem}
.lema{margin:6px 0 0;color:var(--amarillo);font-weight:600;font-size:.85rem;letter-spacing:.06em}
main{max-width:1000px;margin:0 auto;padding:14px;display:grid;gap:14px;grid-template-columns:minmax(0,3fr) minmax(0,2fr)}
@media(max-width:760px){main{grid-template-columns:1fr}}
.col{display:grid;gap:14px;align-content:start}
.panel{background:var(--panel);border:1px solid var(--borde);border-radius:10px;padding:12px}
.panel h2{margin:0 0 10px;font-size:.8rem;letter-spacing:.14em;color:var(--gris);text-transform:uppercase}
.marcador{display:grid;grid-template-columns:1fr 1fr 1fr;gap:8px;text-align:center}
.dato{background:#0a0912;border:1px solid var(--borde);border-radius:8px;padding:10px}
.dato b{display:block;font-size:2.4rem;font-variant-numeric:tabular-nums;line-height:1.1}
.dato small{color:var(--gris);font-size:.72rem;letter-spacing:.08em;text-transform:uppercase}
.tu b{color:var(--verde)} .bot b{color:var(--rojo)} .emp b{color:var(--gris)}
.escena{margin-top:10px;min-height:120px;display:flex;flex-direction:column;align-items:center;justify-content:center;text-align:center;
  border:1px solid var(--borde);border-radius:10px;background:#0a0912;padding:10px}
#grande{font-size:3.2rem;font-weight:800;letter-spacing:.04em;line-height:1.1}
#grande.cuenta{font-size:5rem;color:var(--amarillo);text-shadow:0 0 18px rgba(255,210,31,.5)}
#grande.gana{color:var(--verde);text-shadow:0 0 14px rgba(61,220,151,.5)}
#grande.pierde{color:var(--rojo);text-shadow:0 0 14px rgba(255,77,109,.5)}
#grande.empate{color:var(--acento)}
#grande.chico{font-size:1.6rem;color:var(--gris)}
#grande.campeon{font-size:2.2rem;color:var(--amarillo);text-shadow:0 0 18px rgba(255,210,31,.6)}
.meta{text-align:center;font-size:.85rem;color:var(--amarillo);font-weight:600;margin-bottom:8px}
.titulos{text-align:center;margin-top:10px;font-size:.9rem;color:var(--gris)}
#msgJuego{margin-top:6px;font-size:.9rem;color:var(--gris)}
.botones{display:flex;gap:8px;margin-top:10px}
button{flex:1;padding:10px;border-radius:8px;border:1px solid var(--acento);background:transparent;color:var(--acento);font-weight:600;cursor:pointer}
button:hover{background:rgba(167,139,250,.12)}
button.jugar{font-size:1.3rem;padding:14px;border-color:var(--amarillo);color:#111;background:var(--amarillo);letter-spacing:.1em}
button.jugar:hover{background:#ffe066}
button.jugar:disabled{opacity:.45;cursor:default}
button.peligro{border-color:var(--rojo);color:var(--rojo)}
button.peligro:hover{background:rgba(255,77,109,.1)}
.jugada{display:grid;grid-template-columns:minmax(0,1fr) minmax(0,1fr);gap:10px;align-items:start}
.foto{position:relative;width:100%;aspect-ratio:4/3;background:#000;border:1px solid var(--borde);border-radius:8px;overflow:hidden}
.foto img{position:absolute;inset:0;width:100%;height:100%;object-fit:cover}
.foto span{position:absolute;inset:0;display:flex;align-items:center;justify-content:center;color:var(--gris);font-size:.85rem;text-align:center;padding:8px}
.manos{display:grid;gap:8px}
.mano{display:flex;align-items:center;gap:10px;background:#0a0912;border:1px solid var(--borde);border-radius:8px;padding:8px 10px}
.mano i{font-style:normal;font-size:2.2rem;width:46px;text-align:center}
.mano small{display:block;color:var(--gris);font-size:.7rem;letter-spacing:.08em;text-transform:uppercase}
.mano b{font-size:1.1rem}
.mano.tu{border-color:rgba(61,220,151,.4)} .mano.bot{border-color:rgba(255,77,109,.4)}
.video{position:relative;width:100%;aspect-ratio:4/3;background:#000;border:1px solid var(--borde);border-radius:8px;overflow:hidden}
.video img{position:absolute;inset:0;width:100%;height:100%}
.camOff{position:absolute;inset:0;display:flex;flex-direction:column;align-items:center;justify-content:center;text-align:center;color:var(--gris);font-weight:600}
.camOff small{font-weight:400;margin-top:4px}
.envio{margin:4px 0 10px;padding:10px;border:1px solid var(--borde);border-radius:8px;background:#0a0912}
.envioFila{display:flex;align-items:center;gap:4px;font-size:.9rem}
.envioFila b{flex:1;font-weight:600}
.seg{font-variant-numeric:tabular-nums;color:var(--gris);font-size:.85rem}
.seg.lento{color:var(--rojo)}
.pasos{display:grid;grid-template-columns:repeat(4,1fr);gap:4px;margin:8px 0 6px}
.pasos i{height:5px;border-radius:3px;background:#221d38}
.pasos i.hecho{background:#6d56c9}
.pasos i.activo{background:var(--acento);box-shadow:0 0 8px var(--acento);animation:parpadeo 1s infinite}
@keyframes parpadeo{50%{opacity:.35}}
@media(prefers-reduced-motion:reduce){.pasos i.activo{animation:none}}
[hidden]{display:none!important}
.estado{display:flex;justify-content:space-between;align-items:center;gap:8px;margin-top:8px;font-size:.85rem;color:var(--gris)}
.punto{display:inline-block;width:9px;height:9px;border-radius:50%;background:var(--gris);margin-right:6px;vertical-align:middle}
.punto.ok{background:var(--verde);box-shadow:0 0 8px var(--verde)}
.punto.mal{background:var(--rojo);box-shadow:0 0 8px var(--rojo)}
.punto.trabajando{background:var(--amarillo);box-shadow:0 0 8px var(--amarillo)}
label{display:flex;justify-content:space-between;align-items:center;gap:10px;margin:8px 0;font-size:.9rem}
input[type=checkbox]{width:20px;height:20px;accent-color:var(--acento)}
input[type=text],input[type=password]{flex:1;min-width:0;padding:8px;border-radius:6px;border:1px solid var(--borde);background:#000;color:var(--texto)}
select{flex:1;min-width:0;padding:8px;border-radius:6px;border:1px solid var(--borde);background:#000;color:var(--texto)}
input:focus,select:focus{outline:1px solid var(--acento)}
#staIp a{color:var(--acento);font-weight:600;word-break:break-all}
.redes{margin-top:8px;max-height:220px;overflow:auto;border:1px solid var(--borde);border-radius:8px}
.redes:empty{display:none}
.red{display:flex;justify-content:space-between;align-items:center;padding:9px 10px;border-bottom:1px solid var(--borde);cursor:pointer;font-size:.9rem}
.red:last-child{border-bottom:0}
.red:hover,.red.sel{background:rgba(167,139,250,.1)}
.barras{display:inline-flex;align-items:flex-end;gap:2px;height:14px;margin-left:8px}
.barras i{width:3px;background:#2e2850;border-radius:1px}
.barras i.on{background:var(--acento)}
.formRed{margin-top:8px;padding:10px;border:1px dashed #6d56c9;border-radius:8px}
.msg{font-size:.82rem;color:var(--gris);margin-top:6px;min-height:1em}
.historial{grid-column:1/-1}
#logTxt{display:block;width:100%;height:280px;resize:vertical;padding:10px;border-radius:8px;border:1px solid var(--borde);
  background:#000;color:#cfc4ff;font:12px/1.5 ui-monospace,Consolas,"Courier New",monospace;white-space:pre;overflow:auto}
#logTxt:focus{outline:1px solid var(--acento)}
.info{font-size:.8rem;color:var(--gris);margin-top:8px;line-height:1.5}
.ok{color:var(--verde)} .mal{color:var(--rojo)}
.claveAviso{margin-top:8px;padding:8px 10px;border-radius:8px;border:1px solid var(--borde);font-weight:600;font-size:.9em}
.claveAviso.ok{border-color:var(--verde);background:rgba(61,220,151,.08)}
.claveAviso.mal{border-color:var(--rojo);background:rgba(255,77,109,.08)}
footer{text-align:center;color:var(--gris);font-size:.8rem;padding:14px;border-top:1px solid var(--borde)}
footer b{color:var(--acento)}
</style>
</head>
<body>
<header>
  <h1>RETOBOT <span>AI</span></h1>
  <p class="sub">Piedra, papel o tijera con ESP32-CAM</p>
  <p class="lema">Tu contra la inteligencia artificial.</p>
</header>

<main>
  <div class="col">
    <section class="panel">
      <h2>Marcador</h2>
      <div class="meta" id="meta">Gana la partida el primero en llegar a 5</div>
      <div class="marcador">
        <div class="dato tu"><small>Tu</small><b id="ganaTu">0</b></div>
        <div class="dato bot"><small>RetoBot</small><b id="ganaBot">0</b></div>
        <div class="dato emp"><small>Empates</small><b id="empates">0</b></div>
      </div>
      <div class="escena">
        <div id="grande" class="chico">Listo</div>
        <div id="msgJuego">--</div>
      </div>
      <div class="botones">
        <button id="btnJugar" class="jugar" onclick="control('jugar',1)">JUGAR</button>
      </div>
      <div class="titulos">Partidas ganadas: <b class="ok">Tu <span id="titTu">0</span></b> &middot; <b class="mal">RetoBot <span id="titBot">0</span></b></div>
      <div class="botones">
        <button class="peligro" onclick="reiniciarTodo()">Reiniciar todo</button>
      </div>
      <div class="estado">
        <span><span id="punto" class="punto"></span><span id="txtEstado">Conectando...</span></span>
        <span id="partidas">--</span>
      </div>
      <p class="info">Presiona el pulsador (o JUGAR). La pantalla cuenta 3, 2, 1 y al llegar a 0 RetoBot muestra su jugada:
        en ese momento pon tu mano frente a la camara. La IA revisa la foto y dice quien gano.</p>
    </section>

    <section class="panel">
      <h2>Camara</h2>
      <label style="margin-top:0">Ver camara <input id="verCam" type="checkbox"></label>
      <div class="video">
        <img id="cam" alt="Camara" hidden>
        <div id="camOff" class="camOff">Camara apagada<br><small>Marca "Ver camara" para acomodar tu mano en la imagen</small></div>
      </div>
      <label>Voltear vertical <input id="vflip" type="checkbox"></label>
      <label>Espejo horizontal <input id="hmirror" type="checkbox"></label>
      <p class="info">Si la camara se ve de cabeza, activa los dos. Se guarda y la IA ve la imagen ya girada.</p>
    </section>
  </div>

  <div class="col">
    <section class="panel">
      <h2>Ultima jugada</h2>
      <div class="jugada">
        <div class="foto"><img id="foto" alt="Foto de tu mano" hidden><span id="fotoNo">Todavia no hay fotos</span></div>
        <div class="manos">
          <div class="mano tu"><i id="iconoTu">&#10067;</i><div><small>Tu</small><b id="jugadaTu">--</b></div></div>
          <div class="mano bot"><i id="iconoBot">&#10067;</i><div><small>RetoBot</small><b id="jugadaBot">--</b></div></div>
          <div class="info" id="detalleIA" style="margin-top:0"></div>
        </div>
      </div>
    </section>

    <section class="panel">
      <h2>Conexion Wi-Fi</h2>
      <p class="info" style="margin-top:0">Red propia: <b id="apNombre">RetoBotAI</b> &middot; <span id="apIp">192.168.4.1</span><br>
        Red de casa: <b id="staEstado">--</b><br><span id="staIp"></span></p>
      <div class="botones">
        <button onclick="buscarRedes()">Buscar redes</button>
        <button class="peligro" onclick="olvidarRed()">Olvidar red</button>
      </div>
      <div id="listaRedes" class="redes"></div>
      <div id="formRed" class="formRed" hidden>
        <div style="margin-bottom:6px">Conectar a <b id="redElegida"></b></div>
        <label id="filaClave">Contrasena <input id="claveRed" type="password" autocomplete="off"></label>
        <div class="botones"><button onclick="conectarRed()">Conectar</button></div>
      </div>
      <div id="msgWifi" class="msg"></div>
    </section>

    <section class="panel">
      <h2>Inteligencia artificial</h2>
      <p class="info" style="margin-top:0">Motor: <b id="iaMotor">--</b><br>Estado: <span id="iaEstado">--</span></p>
      <div class="envio">
        <div class="envioFila"><span id="envioPunto" class="punto"></span><b id="envioFase">--</b><span id="envioSeg" class="seg"></span></div>
        <div class="pasos" id="pasos"><i></i><i></i><i></i><i></i></div>
        <div class="info" id="envioUltimo">Todavia no hay consultas</div>
        <div class="info" id="envioDatos"></div>
      </div>
      <label>Proveedor <select id="iaProv"><option value="deepseek">DeepSeek (api.deepseek.com)</option><option value="openrouter">OpenRouter (openrouter.ai)</option></select></label>
      <label>Modelo <input id="iaModelo" type="text"></label>
      <label>Clave API <input id="iaClave" type="password" autocomplete="off"></label>
      <div id="claveAviso" class="claveAviso">--</div>
      <div class="botones">
        <button onclick="guardarIA()">Guardar</button>
        <button class="peligro" onclick="borrarClave()">Borrar clave</button>
      </div>
      <div id="msgIa" class="msg"></div>
      <p class="info">La IA solo se consulta una vez por jugada. Consultas: <b id="iaConsultas">0</b>. Cada foto analizada se cobra en tu cuenta del proveedor.
        Las claves de OpenRouter empiezan con <b>sk-or-</b> y se detectan solas.</p>
    </section>

    <section class="panel">
      <h2>Partida</h2>
      <p class="info" style="margin-top:0">Pantalla OLED: <b id="oledEstado">--</b><br>Pulsador: IO13 a GND</p>
      <p class="info" id="uptime"></p>
    </section>
  </div>

  <section class="panel historial">
    <h2>Historial de acciones y resultados</h2>
    <textarea id="logTxt" readonly wrap="off" spellcheck="false" aria-label="Historial"></textarea>
    <div class="botones">
      <button onclick="copiarLog()">Copiar todo</button>
      <button id="btnPausa" onclick="pausarLog()">Pausar</button>
      <button onclick="descargarLog()">Descargar .txt</button>
      <button class="peligro" onclick="$('logTxt').value=''">Limpiar vista</button>
    </div>
    <div id="msgLog" class="msg">La placa guarda las ultimas 300 lineas. Hora = tiempo desde que se encendio (hh:mm:ss.mmm).</div>
  </section>
</main>

<footer>Autor: <b>Programador Novato</b> &middot; RetoBot AI</footer>

<script>
const $=id=>document.getElementById(id);
const ICONO={piedra:'✊',papel:'✋',tijera:'✌️',nada:'❓'};
const NOMBRE={piedra:'PIEDRA',papel:'PAPEL',tijera:'TIJERA',nada:'--'};
// Video apagado por defecto: al marcar "Ver camara" se piden cuadros a /captura
// uno tras otro (no hay servidor de video aparte: ahorra conexiones de la placa).
$('verCam').checked=false;
let camTimer=null;
function siguienteCuadro(ms){
  clearTimeout(camTimer);
  camTimer=setTimeout(()=>{if($('verCam').checked)$('cam').src='/captura?t='+Date.now();},ms);
}
$('cam').addEventListener('load',()=>siguienteCuadro(60));
$('cam').addEventListener('error',()=>siguienteCuadro(1000));
$('verCam').addEventListener('change',e=>{
  const on=e.target.checked;
  if(on)siguienteCuadro(0);else{clearTimeout(camTimer);$('cam').removeAttribute('src');}
  $('cam').hidden=!on;$('camOff').hidden=on;
});
let iaCargada=false,redSel=null,buscando=false,staClave=null,fotoVista=0;

function reiniciarTodo(){
  if(confirm('Borrar TODO: marcador, rondas y partidas ganadas?'))control('reiniciar',1);
}
function control(v,val){return fetch('/control?var='+v+'&val='+val).catch(()=>{});}
function post(url,datos){return fetch(url,{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:new URLSearchParams(datos).toString()});}
$('vflip').addEventListener('change',e=>control('vflip',e.target.checked?1:0));
$('hmirror').addEventListener('change',e=>control('hmirror',e.target.checked?1:0));

// ---------- Wi-Fi ----------
function barras(rssi){const n=rssi>-55?4:rssi>-65?3:rssi>-75?2:1;let h='<span class="barras">';
  for(let i=1;i<=4;i++)h+='<i class="'+(i<=n?'on':'')+'" style="height:'+(i*3+2)+'px"></i>';return h+'</span>';}
async function buscarRedes(){
  if(buscando)return;buscando=true;$('msgWifi').textContent='Buscando redes...';$('listaRedes').innerHTML='';$('formRed').hidden=true;
  try{
    let d=await (await fetch('/redes?nuevo=1')).json();
    for(let i=0;i<20&&d.buscando;i++){await new Promise(r=>setTimeout(r,1000));d=await (await fetch('/redes')).json();}
    if(d.buscando){$('msgWifi').textContent='La busqueda tardo demasiado, intenta de nuevo.';return;}
    const redes=(d.redes||[]).sort((a,b)=>b.r-a.r);
    $('msgWifi').textContent=redes.length?redes.length+' redes encontradas. Toca una para conectarte.':'No se encontraron redes.';
    const lista=$('listaRedes');
    for(const r of redes){
      const fila=document.createElement('div');fila.className='red';
      const nom=document.createElement('span');nom.textContent=r.s;
      const der=document.createElement('span');der.innerHTML=(r.c?'&#128274;':'')+barras(r.r);
      fila.append(nom,der);
      fila.onclick=()=>{document.querySelectorAll('.red').forEach(x=>x.classList.remove('sel'));fila.classList.add('sel');
        redSel=r;$('redElegida').textContent=r.s;$('filaClave').hidden=!r.c;$('claveRed').value='';$('formRed').hidden=false;if(r.c)$('claveRed').focus();};
      lista.append(fila);
    }
  }catch(e){$('msgWifi').textContent='Error al buscar redes.';}
  finally{buscando=false;}
}
async function conectarRed(){
  if(!redSel)return;
  await post('/wifi',{ssid:redSel.s,pass:$('claveRed').value}).catch(()=>{});
  $('claveRed').value='';$('formRed').hidden=true;$('listaRedes').innerHTML='';
  $('msgWifi').textContent='Conectando a '+redSel.s+'... Si tu celular se desconecta un momento, vuelve a conectarte a RetoBotAI.';
}
// Enter en la contrasena = Conectar; Enter en la clave API = Guardar
$('claveRed').addEventListener('keydown',e=>{if(e.key==='Enter'){e.preventDefault();conectarRed();}});
$('iaClave').addEventListener('keydown',e=>{if(e.key==='Enter'){e.preventDefault();guardarIA();}});
async function olvidarRed(){
  if(!confirm('Olvidar la red de casa guardada?'))return;
  await post('/olvidar',{}).catch(()=>{});$('msgWifi').textContent='Red olvidada.';
}

// ---------- IA ----------
const MODELOS={deepseek:'deepseek-flash',openrouter:'deepseek/deepseek-v4.1-flash'};
function ajustarModeloWeb(){const p=$('iaProv').value,m=$('iaModelo').value.trim();
  if(!m||m.includes('/')!==(p==='openrouter'))$('iaModelo').value=MODELOS[p];}
$('iaProv').addEventListener('change',ajustarModeloWeb);
$('iaClave').addEventListener('input',e=>{const v=e.target.value.trim();
  if(v.length>6){$('iaProv').value=v.startsWith('sk-or-')?'openrouter':'deepseek';ajustarModeloWeb();}});
async function guardarIA(){
  const datos={prov:$('iaProv').value,modelo:$('iaModelo').value.trim()};
  if($('iaClave').value.trim())datos.clave=$('iaClave').value.trim();
  const r=await post('/ia',datos).catch(()=>null);
  $('iaClave').value='';
  $('msgIa').textContent=r&&r.ok?(datos.clave?'Clave API guardada en la placa.':'Configuracion guardada.'):'No se pudo guardar.';
}
async function borrarClave(){
  if(!confirm('Borrar la clave API guardada?'))return;
  await post('/ia',{borrar:1}).catch(()=>{});$('msgIa').textContent='Clave borrada.';
}

// ---------- Juego ----------
function pintarJuego(j){
  $('ganaTu').textContent=j.ganaTu;$('ganaBot').textContent=j.ganaBot;$('empates').textContent=j.empates;
  $('partidas').textContent=j.partidas+' rondas';
  $('meta').textContent='Gana la partida el primero en llegar a '+j.meta;
  $('titTu').textContent=j.titTu;$('titBot').textContent=j.titBot;
  $('btnJugar').textContent=j.campeon?'NUEVA PARTIDA':'JUGAR';
  const g=$('grande');let t,c='chico';
  if(j.estado==='cuenta'){t=j.cuenta;c='cuenta';}
  else if(j.estado==='foto'){t=ICONO[j.bot]+' YA!';c='cuenta';}
  else if(j.estado==='pensando'){t='Pensando...';}
  else if(j.estado==='resultado'){
    if(j.res===1){t='GANASTE!';c='gana';}else if(j.res===2){t='GANO RETOBOT';c='pierde';}
    else if(j.res===3){t='EMPATE';c='empate';}else t='No vi tu mano';
  }
  else if(j.estado==='error'){t='Ups';c='pierde';}
  else t=j.noListo?'No listo':'Listo';
  // Fin de la partida (alguien llego a la meta)
  if(j.campeon&&(j.estado==='espera'||(j.estado==='resultado'&&j.res!==4))){
    t=j.campeon===1?'🏆 GANASTE LA PARTIDA!':'🤖 RETOBOT GANA LA PARTIDA';c='campeon';
  }
  g.textContent=t;g.className=c;
  $('msgJuego').textContent=j.estado==='espera'&&j.noListo?('No se puede jugar: '+j.noListo):j.msg;
  $('btnJugar').disabled=['cuenta','foto','pensando'].includes(j.estado);
  // Ultima jugada
  const mostrarTu=j.estado==='resultado'||j.estado==='espera';
  const tu=mostrarTu&&j.ronda?j.tu:'nada';
  $('iconoTu').textContent=ICONO[tu]||ICONO.nada;$('jugadaTu').textContent=j.ronda&&mostrarTu?(NOMBRE[j.tu]||'--'):'--';
  const verBot=j.ronda&&j.estado!=='cuenta';
  $('iconoBot').textContent=verBot?ICONO[j.bot]:ICONO.nada;$('jugadaBot').textContent=verBot?NOMBRE[j.bot]:'--';
  $('detalleIA').textContent=j.desc&&mostrarTu?('IA: '+j.desc+' ('+Math.round(j.conf*100)+'%)'):'';
  if(!j.ronda){fotoVista=0;$('foto').hidden=true;$('fotoNo').hidden=false;}
  else if(j.foto&&j.foto!==fotoVista){fotoVista=j.foto;$('foto').src='/foto?n='+j.foto;$('foto').hidden=false;$('fotoNo').hidden=true;}
  $('oledEstado').textContent=j.oled?'conectada':'NO encontrada (revisa SDA=IO15, SCL=IO14)';
  $('oledEstado').className=j.oled?'ok':'mal';
}

// ---------- Estado ----------
async function actualizar(){
  let espera=500;
  try{
    const d=await (await fetch('/estado',{cache:'no-store'})).json();
    const j=d.juego,ia=d.ia;
    pintarJuego(j);
    if(['cuenta','foto'].includes(j.estado))espera=200;
    const trabajando=/^\d\/4 /.test(ia.fase||'');
    $('punto').className='punto '+(!d.ok?'mal':(trabajando?'trabajando':(j.noListo?'mal':'ok')));
    $('txtEstado').textContent=!d.ok?'Error: '+d.error:(trabajando?'IA trabajando':(j.noListo?j.noListo:'Listo para jugar'));
    $('vflip').checked=d.cam.vf;$('hmirror').checked=d.cam.hm;

    const w=d.wifi;
    $('apNombre').textContent=w.ap;$('apIp').textContent=w.apIp;
    $('staEstado').textContent=w.estado;$('staEstado').className=w.sta?'ok':'';
    // Enlaces de la red de casa (se abren en otra ventana). Solo se rehacen si cambian.
    const clave=w.sta?(w.ip+'|'+w.local):'';
    if(clave!==staClave){
      staClave=clave;const s=$('staIp');s.textContent='';
      if(w.sta){
        const enlace=u=>{const a=document.createElement('a');a.href=u;a.textContent=u;a.target='_blank';a.rel='noopener';return a;};
        s.append('En tu casa: ',enlace('http://'+w.ip+'/'),' o ',enlace('http://'+w.local+'/'),' · senal ',Object.assign(document.createElement('span'),{id:'staRssi'}));
      }
    }
    if(w.sta)$('staRssi').textContent=w.rssi+' dBm';

    $('iaMotor').textContent=ia.motor;$('iaEstado').textContent=ia.estado;
    $('iaEstado').className=ia.estado.indexOf('Error')===0?'mal':'';
    const m=/^(\d)\/4 /.exec(ia.fase||''),paso=m?+m[1]:0;
    $('envioFase').textContent=(ia.fase||'--').replace(/^\d\/4 /,(m?'Paso '+paso+' de 4: ':''));
    $('envioSeg').textContent=paso?ia.faseSeg+' s':'';
    $('envioSeg').className='seg'+(paso===3&&ia.faseSeg>=15?' lento':'');
    $('envioPunto').className='punto '+(paso?'trabajando':(ia.estado.indexOf('Error')===0?'mal':'ok'));
    [...$('pasos').children].forEach((el,i)=>el.className=paso?(i+1<paso?'hecho':(i+1===paso?'activo':'')):'');
    $('envioUltimo').textContent=ia.ultimoHace>=0?('Ultimo resultado (hace '+ia.ultimoHace+' s): '+ia.ultimo):ia.ultimo;
    $('envioDatos').textContent='Consultas: '+ia.consultas+(ia.kb?' · foto '+ia.kb+' KB':'')+(ia.http?' · HTTP '+ia.http:'')+(ia.ms?' · '+(ia.ms/1000).toFixed(1)+' s':'')+' · RAM libre '+ia.ram+' KB';
    $('iaConsultas').textContent=ia.consultas;
    $('iaClave').placeholder=ia.clave?'configurada (escribe para cambiarla)':'pega aqui tu clave API';
    const aviso=$('claveAviso'),nomProv=ia.prov==='openrouter'?'OpenRouter':'DeepSeek';
    aviso.textContent=ia.clave?'✔ Clave API guardada ('+nomProv+'). Ya puedes jugar.':'✖ Falta la clave API: pegala arriba y pulsa Guardar.';
    aviso.className='claveAviso '+(ia.clave?'ok':'mal');
    if(!iaCargada){$('iaProv').value=ia.prov;$('iaModelo').value=ia.modelo;iaCargada=true;}
    $('uptime').textContent='Encendido hace '+d.uptime+' s';
  }catch(e){
    $('punto').className='punto mal';$('txtEstado').textContent='Sin conexion con RetoBot AI';
  }
  setTimeout(actualizar,espera);
}
actualizar();

// ---------- Historial ----------
let logDesde=0,logPausa=false;
const logTxt=$('logTxt');
async function leerLog(){
  if(!logPausa){
    try{
      const t=await (await fetch('/log?desde='+logDesde,{cache:'no-store'})).text();
      const nl=t.indexOf('\n');
      const sig=parseInt(t.slice(1,nl<0?t.length:nl),10);
      if(!isNaN(sig)){
        if(sig<logDesde)logTxt.value+='----- La placa se reinicio -----\n';
        const lineas=nl<0?'':t.slice(nl+1);
        logDesde=sig;
        if(lineas){
          const abajo=logTxt.scrollTop+logTxt.clientHeight>=logTxt.scrollHeight-30;
          logTxt.value+=lineas;
          const todas=logTxt.value.split('\n');
          if(todas.length>3000)logTxt.value=todas.slice(-3000).join('\n');
          if(abajo)logTxt.scrollTop=logTxt.scrollHeight;
        }
      }
    }catch(e){}
  }
  setTimeout(leerLog,1000);
}
function textoLog(){return 'RetoBot AI - historial copiado el '+new Date().toLocaleString()+'\n'+logTxt.value;}
async function copiarLog(){
  const txt=textoLog();
  let ok=false;
  try{if(window.isSecureContext&&navigator.clipboard){await navigator.clipboard.writeText(txt);ok=true;}}catch(e){}
  if(!ok){  // http://192.168.4.1 no es "seguro": se usa el metodo clasico
    const ta=document.createElement('textarea');ta.value=txt;ta.style.cssText='position:fixed;top:0;left:0;opacity:0';
    document.body.append(ta);ta.select();
    try{ok=document.execCommand('copy');}catch(e){}
    ta.remove();
  }
  $('msgLog').textContent=ok?'Historial copiado. Ya puedes pegarlo (Ctrl + V).':'No se pudo copiar solo: haz clic en el recuadro, Ctrl + A y Ctrl + C.';
}
function pausarLog(){logPausa=!logPausa;$('btnPausa').textContent=logPausa?'Reanudar':'Pausar';
  $('msgLog').textContent=logPausa?'Pausado: puedes seleccionar con calma. Las lineas nuevas llegaran al reanudar.':'Recibiendo lineas nuevas.';}
function descargarLog(){
  const a=document.createElement('a');
  a.href=URL.createObjectURL(new Blob([textoLog()],{type:'text/plain'}));
  a.download='retobot_historial.txt';document.body.append(a);a.click();a.remove();
}
leerLog();
</script>
</body>
</html>
)rawliteral";
