"""Demo IMAP server for plan screenshot-bugs, task 18.16.9 (no TLS, made-up mail).
Usage: python3 mail-demo-imapd.py LAN_ADDRESS   (port 1143; prints each command)"""
import re, socketserver, sys
F=["INBOX","Drafts","Sent","Archive","Spam","Trash"]
B1=("Hello!\r\n\r\nThis is a demo message, shown in the Mail window of the\r\nAce of Clubs homebrew computer.\r\n\r\n"
 "- Folders are in the tree on the left\r\n- Messages are in the list at the top\r\n- The text of the message is here\r\n\r\nHave fun,\r\nAlice\r\n")
M=[(1,"Carol Example","carol","Welcome to the demo mailbox","17-Dec-2026 09:12:00 +0000",True),
 (2,"Build Server","build","Nightly build finished","18-Dec-2026 03:00:00 +0000",True),
 (3,"Bob Example","bob","Lunch on Friday?","19-Dec-2026 12:40:00 +0000",True),
 (4,"Dave Example","dave","Schematic review notes","20-Dec-2026 16:05:00 +0000",True),
 (5,"Bob Example","bob","Re: Lunch on Friday?","21-Dec-2026 10:22:00 +0000",False),
 (6,"Alice Example","alice","Hello from a homebrew computer","21-Dec-2026 18:30:00 +0000",False)]
def rfc(d): 
    a=d.split("-"); return f"{a[0]} {a[1]} {a[2]}"
def env(m): return (f'("{rfc(m[4])}" "{m[3]}" (("{m[1]}" NIL "{m[2]}" "example.com")) (("{m[1]}" NIL "{m[2]}" "example.com")) '
 f'(("{m[1]}" NIL "{m[2]}" "example.com")) (("Demo User" NIL "demo" "example.com")) NIL NIL NIL "<{m[0]}@example.com>")')
class H(socketserver.StreamRequestHandler):
    def w(s,t): s.wfile.write(t.encode()+b"\r\n")
    def handle(s):
        s.w("* OK demo ready"); box="INBOX"
        for raw in s.rfile:
            l=raw.decode("latin-1").strip(); print(re.sub(r"LOGIN.*","LOGIN ...",l),flush=True)
            tag,_,c=l.partition(" "); u=c.upper()
            msgs=M if box=="INBOX" else []
            if u=="CAPABILITY": s.w("* CAPABILITY IMAP4rev1 UIDPLUS MOVE")
            elif u.startswith("LIST"):
                for f in F: s.w(f'* LIST (\\HasNoChildren) "/" "{f}"')
            elif u.startswith("SELECT"):
                box=c.split(None,1)[1].strip('"'); msgs=M if box=="INBOX" else []
                s.w("* FLAGS (\\Seen \\Answered \\Deleted)"); s.w(f"* {len(msgs)} EXISTS"); s.w("* 0 RECENT")
                s.w("* OK [UIDVALIDITY 1] ok"); s.w("* OK [UIDNEXT 7] ok")
            elif u.startswith("UID SEARCH"): s.w("* SEARCH"+"".join(f" {m[0]}" for m in msgs))
            elif u.startswith("UID FETCH"):
                sset,items=c.split(None,3)[2:4]; ids=set()
                for p in sset.split(","):
                    a,_,z=p.partition(":"); a=int(a) if a!="*" else 6; z=a if not z else 6 if z=="*" else int(z); ids|=set(range(min(a,z),max(a,z)+1))
                for i,m in enumerate(msgs,1):
                    if m[0] not in ids: continue
                    fl="\\Seen" if m[5] else ""; body=B1 if m[0]==6 else "Demo text.\r\n"
                    hdr=(f"From: {m[1]} <{m[2]}@example.com>\r\nTo: Demo User <demo@example.com>\r\nSubject: {m[3]}\r\n"
                         f"Date: {rfc(m[4])}\r\nMessage-ID: <{m[0]}@example.com>\r\nContent-Type: text/plain; charset=utf-8\r\n\r\n")
                    k=re.search(r"BODY\.PEEK\[(.*?)\]",items)
                    if k:
                        d=hdr if k[1].startswith("HEADER") else body
                        s.w(f"* {i} FETCH (UID {m[0]} BODY[{k[1]}]<0> {{{len(d)}}}"); s.wfile.write(d.encode()); s.w(")")
                    elif "BODYSTRUCTURE" in items: s.w(f'* {i} FETCH (UID {m[0]} BODYSTRUCTURE ("TEXT" "PLAIN" ("CHARSET" "UTF-8") NIL NIL "7BIT" {len(body)} {body.count(chr(10))} NIL NIL NIL))')
                    elif "ENVELOPE" in items: s.w(f'* {i} FETCH (UID {m[0]} FLAGS ({fl}) INTERNALDATE "{m[4]}" RFC822.SIZE {len(hdr+body)} ENVELOPE {env(m)})')
                    else: s.w(f"* {i} FETCH (UID {m[0]} FLAGS ({fl}))")
            elif u=="LOGOUT": s.w("* BYE bye"); s.w(tag+" OK done"); return
            s.w(tag+" OK done")
class T(socketserver.ThreadingTCPServer): allow_reuse_address=True; daemon_threads=True
T((sys.argv[1],1143),H).serve_forever()
