#!/usr/bin/env python3
"""
Asistente opcional de escritorio para capturar automaticamente el redirect OAuth2 PKCE
de Spotify en http://127.0.0.1:8888/callback y mostrar la URL lista para pegar en Telegram
(si vinculas directamente desde el telefono movil, NO necesitas ejecutar este script).
"""
import http.server
import urllib.parse

HOST = "127.0.0.1"
PORT = 8888


class CallbackHandler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        parsed = urllib.parse.urlparse(self.path)
        full_url = f"http://{HOST}:{PORT}{self.path}"
        qs = urllib.parse.parse_qs(parsed.query)
        code = qs.get("code", [""])[0]

        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.end_headers()

        if code:
            html = f"""<!doctype html><html><body style="font-family:sans-serif;background:#F4F1EA;color:#2C2C2C;padding:32px">
            <h2>&#9989; Spotify autorizado para tu eJournal</h2>
            <p>Copia esta URL completa y enviala a tu bot de Telegram <b>@eJournalManu_bot</b>:</p>
            <textarea style="width:100%;height:90px;font-size:14px">{full_url}</textarea>
            </body></html>"""
            print("\n[OK] Pega esta URL en @eJournalManu_bot:\n" + full_url + "\n")
        else:
            html = "<html><body><h3>No se recibio parametro code=</h3></body></html>"

        self.wfile.write(html.encode("utf-8"))

    def log_message(self, fmt, *args):
        return


if __name__ == "__main__":
    print(f"Escuchando callback de Spotify en http://{HOST}:{PORT}/callback ...")
    with http.server.HTTPServer((HOST, PORT), CallbackHandler) as httpd:
        httpd.handle_request()
