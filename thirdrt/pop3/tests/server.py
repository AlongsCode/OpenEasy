"""An isolated, one-message POP3 fixture. No external mailboxes."""
import socketserver,sys,threading,subprocess
mail=b"""From: Test <local@example.invalid>
To: local@example.invalid
Reply-To: reply@example.invalid
Subject: =?UTF-8?B?5rWL6K+V?=
Date: Tue, 15 Nov 2022 08:12:31 +0000
MIME-Version: 1.0
Content-Type: multipart/mixed; boundary=foo

--foo
Content-Type: text/plain; charset=UTF-8

.dot
--foo
Content-Type: text/html; charset=utf-8

<b>Hi</b>
--foo
Content-Type: application/octet-stream; name=a.bin
Content-Disposition: inline; filename=a.bin
Content-Transfer-Encoding: base64

AAEC/w==
--foo--
""".replace(b"\n",b"\r\n")
class Server(socketserver.StreamRequestHandler):
    def handle(self):
        self.wfile.write(b"+OK local\r\n")
        for raw in self.rfile:
            items=raw.strip().split()
            verb=items[0]
            body=b""
            if verb==b"STAT":body=b"1 %d"%len(mail)
            elif verb in (b"LIST",b"UIDL"):
                body=b"1 "+(str(len(mail)).encode() if verb==b"LIST" else b"one")
                if len(items)==1:body=b"\r\n"+body+b"\r\n."
            elif verb in (b"RETR",b"TOP"):
                content=mail if verb==b"RETR" else mail.partition(b"\r\n\r\n")[0]+b"\r\n\r\n"
                body=b"\r\n"+content.replace(b"\r\n.",b"\r\n..")+b"."
            elif verb not in (b"USER",b"PASS",b"DELE",b"RSET",b"QUIT"):raise ValueError(verb)
            self.wfile.write(b"+OK "+body+b"\r\n")
            if verb==b"QUIT":break
if __name__=="__main__":
    with socketserver.TCPServer(("127.0.0.1",0),Server) as srv:
        threading.Thread(target=srv.handle_request,daemon=True).start()
        sys.exit(subprocess.run([*sys.argv[1:],str(srv.server_address[1])],timeout=20).returncode)
