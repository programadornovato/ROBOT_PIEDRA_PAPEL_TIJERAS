// RetoBot AI - Filtro de encabezados HTTP (se incluye desde el .ino)
#pragma once
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "esp_http_server.h"
#include "lwip/sockets.h"

// =====================================================================
// FILTRO DE ENCABEZADOS HTTP
// El servidor web del core 1.0.6 solo acepta 512 bytes de encabezados por
// peticion (CONFIG_HTTPD_MAX_REQ_HDR_LEN, ya compilado en el core). Al recargar
// con F5 el navegador agrega mas (Cache-Control, Referer...) y el servidor
// responde "Header fields are too long for server to interpret".
// Este filtro lee la conexion antes que el servidor y le entrega solo la linea
// de la peticion y los encabezados que este programa usa (Host, Content-Length,
// Content-Type). Los demas (User-Agent, Accept, Cookie...) se descartan.
// =====================================================================
enum EstadoFiltro : uint8_t { FH_LINEA, FH_NOMBRE, FH_COPIAR, FH_VALOR_LARGO, FH_DESCARTAR, FH_CUERPO };

struct FiltroHttp {
  EstadoFiltro estado;
  bool guardarAnterior;    // decision del encabezado anterior (lineas que continuan)
  uint8_t nNombre;
  char nombre[40];         // inicio de la linea de encabezado, hasta ':'
  uint32_t largoCuerpo;    // Content-Length de la peticion actual
  uint32_t restante;       // bytes de cuerpo que faltan por pasar
  uint8_t nPend;
  char pend[64];           // salida que no cupo en el buffer del servidor
  char crudo[128];         // lectura directa del socket
};

// Agrega un byte a la salida: al buffer del servidor o, si ya no cabe, a pend.
static inline void filtroEmitir(FiltroHttp *f, char *buf, size_t len, size_t *n, char c) {
  if (f->nPend == 0 && *n < len) buf[(*n)++] = c;
  else if (f->nPend < sizeof(f->pend)) f->pend[f->nPend++] = c;
}

static bool filtroGuardar(const char *nombre, uint8_t n) {
  static const char *permitidos[] = { "host:", "content-length:", "content-type:", "transfer-encoding:" };
  for (const char *p : permitidos)
    if (strlen(p) == n && strncasecmp(nombre, p, n) == 0) return true;
  return false;
}

static void filtroFinEncabezados(FiltroHttp *f) {
  f->restante = f->largoCuerpo;
  f->estado = f->restante ? FH_CUERPO : FH_LINEA;
}

static void filtroByte(FiltroHttp *f, char *buf, size_t len, size_t *n, char c) {
  switch (f->estado) {
    case FH_LINEA:                       // "GET /ruta HTTP/1.1"
      filtroEmitir(f, buf, len, n, c);
      if (c == '\n') { f->estado = FH_NOMBRE; f->nNombre = 0; f->largoCuerpo = 0; }
      break;
    case FH_NOMBRE:                      // inicio de un encabezado o linea vacia
      if (f->nNombre == 0 && c == '\n') { filtroEmitir(f, buf, len, n, c); filtroFinEncabezados(f); break; }
      if (f->nNombre == 1 && f->nombre[0] == '\r' && c == '\n') {
        filtroEmitir(f, buf, len, n, '\r'); filtroEmitir(f, buf, len, n, '\n');
        f->nNombre = 0; filtroFinEncabezados(f); break;
      }
      if (f->nNombre == 0 && (c == ' ' || c == '\t')) {   // continua el encabezado anterior
        f->estado = f->guardarAnterior ? FH_COPIAR : FH_DESCARTAR;
        if (f->guardarAnterior) filtroEmitir(f, buf, len, n, c);
        break;
      }
      if (c == '\n') { f->nNombre = 0; break; }          // linea sin ':' -> se descarta
      f->nombre[f->nNombre++] = c;
      if (c == ':' || f->nNombre >= sizeof(f->nombre)) {
        bool guardar = c == ':' && filtroGuardar(f->nombre, f->nNombre);
        f->guardarAnterior = guardar;
        if (guardar) {
          for (uint8_t i = 0; i < f->nNombre; i++) filtroEmitir(f, buf, len, n, f->nombre[i]);
          f->estado = strncasecmp(f->nombre, "content-length:", f->nNombre) == 0 ? FH_VALOR_LARGO : FH_COPIAR;
        } else f->estado = FH_DESCARTAR;
        f->nNombre = 0;
      }
      break;
    case FH_VALOR_LARGO:                 // valor de Content-Length
      filtroEmitir(f, buf, len, n, c);
      if (c >= '0' && c <= '9') f->largoCuerpo = f->largoCuerpo * 10 + (c - '0');
      if (c == '\n') f->estado = FH_NOMBRE;
      break;
    case FH_COPIAR:
      filtroEmitir(f, buf, len, n, c);
      if (c == '\n') f->estado = FH_NOMBRE;
      break;
    case FH_DESCARTAR:
      if (c == '\n') f->estado = FH_NOMBRE;
      break;
    case FH_CUERPO:
      filtroEmitir(f, buf, len, n, c);
      if (--f->restante == 0) f->estado = FH_LINEA;
      break;
  }
}

// Reemplaza la lectura del servidor para una conexion.
static int recibirFiltrado(httpd_handle_t hd, int fd, char *buf, size_t len, int flags) {
  FiltroHttp *f = (FiltroHttp *)httpd_sess_get_transport_ctx(hd, fd);
  if (!f || (flags & MSG_PEEK)) {
    int r = recv(fd, buf, len, flags);
    if (r < 0) return (errno == EAGAIN || errno == EINTR) ? HTTPD_SOCK_ERR_TIMEOUT : HTTPD_SOCK_ERR_FAIL;
    return r;
  }
  if (len == 0) return 0;
  size_t n = 0;
  // 1) lo que quedo pendiente de la vez anterior
  size_t m = f->nPend < len ? f->nPend : len;
  memcpy(buf, f->pend, m);
  memmove(f->pend, f->pend + m, f->nPend - m);
  f->nPend -= m;
  n = m;
  // 2) leer del socket hasta tener algo que entregar (los encabezados
  //    descartados no cuentan: devolver 0 significaria "conexion cerrada")
  while (n == 0) {
    size_t max = len < sizeof(f->crudo) ? len : sizeof(f->crudo);
    int r = recv(fd, f->crudo, max, flags);
    if (r < 0) return (errno == EAGAIN || errno == EINTR) ? HTTPD_SOCK_ERR_TIMEOUT : HTTPD_SOCK_ERR_FAIL;
    if (r == 0) return 0;
    for (int i = 0; i < r; i++) filtroByte(f, buf, len, &n, f->crudo[i]);
  }
  return (int)n;
}

// Se llama al abrir cada conexion: le pone el filtro.
static esp_err_t abrirConexionFiltrada(httpd_handle_t hd, int fd) {
  FiltroHttp *f = (FiltroHttp *)calloc(1, sizeof(FiltroHttp));
  if (!f) return ESP_OK;               // sin memoria: funciona sin filtro
  httpd_sess_set_transport_ctx(hd, fd, f, free);
  httpd_sess_set_recv_override(hd, fd, recibirFiltrado);
  return ESP_OK;
}
