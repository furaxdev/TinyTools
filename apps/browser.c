/* Web browser: HTTP/1.0 only (no TLS), text and links.
 *
 * The whole network stack is here: RTL8139 driver, ARP, IPv4, DNS and a
 * one-connection TCP. Addresses are those of QEMU's user network. All input
 * from the network is bounds-checked: the app runs without protection. */
#include "../sdk/minimalos.h"

#define RX ((u8 *)0x1900000)	/* DMA buffers, identity-mapped */
#define RXLEN 8192
#define TX ((u8 *)0x1910000)

#define IP_ME 0x0A00020Fu	/* 10.0.2.15 */
#define IP_GW 0x0A000202u	/* 10.0.2.2 */
#define IP_DNS 0x0A000203u	/* 10.0.2.3 */

#define PAGE_MAX 0x40000
#define BAR 40

enum { IDLE, ARP, DNS, SYN, DATA };

static u8 mac[6], gw_mac[6];
static u16 nic;			/* I/O base */
static int tx_slot, rx_off;

static int state, wait, tries, redirects, scroll, height, typing;
static u32 server, snd, rcv;
static u16 port, sport = 40000;
static char url[256], host[128], path[256], previous[256], status[64];
static char page[PAGE_MAX];
static int page_len;
static struct { int x, y, w; char href[200]; } link[64];
static int links;

static const char home[] =
	"<h1>MinimalOS Web</h1><p>Tapez une adresse puis Entr&eacute;e. "
	"HTTP seulement : les sites en HTTPS ne s'ouvrent pas.</p>"
	"<ul><li><a href=http://example.com/>example.com</a></li>"
	"<li><a href=http://info.cern.ch/>info.cern.ch</a>, le premier site web</li>"
	"<li><a href=http://frogfind.com/>frogfind.com</a>, recherche en texte "
	"(service tiers)</li></ul><p>Fl&egrave;ches haut et bas pour d&eacute;filer.</p>";

/* ---- small helpers ---- */

static void out8(u16 p, u8 v)  { __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(p)); }
static void out16(u16 p, u16 v) { __asm__ volatile("outw %0, %1" : : "a"(v), "Nd"(p)); }
static void out32(u16 p, u32 v) { __asm__ volatile("outl %0, %1" : : "a"(v), "Nd"(p)); }
static u8 in8(u16 p) { u8 v; __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(p)); return v; }
static u32 in32(u16 p) { u32 v; __asm__ volatile("inl %1, %0" : "=a"(v) : "Nd"(p)); return v; }

static void mem(void *d, const void *s, int n)
{
	__asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) : : "memory");
}

static int put(char *d, const char *s, int max)	/* returns the length */
{
	int i = 0;

	while (i < max - 1 && s[i])
		d[i] = s[i], i++;
	d[i] = 0;
	return i;
}

static int starts(const char *s, const char *prefix)	/* ignores ASCII case */
{
	for (; *prefix; s++, prefix++)
		if ((*s | 32) != (*prefix | 32))
			return 0;
	return 1;
}

static void be16(u8 *p, u32 v) { p[0] = v >> 8, p[1] = v; }
static void be32(u8 *p, u32 v) { be16(p, v >> 16), be16(p + 2, v); }
static u32 rd16(const u8 *p) { return p[0] << 8 | p[1]; }
static u32 rd32(const u8 *p) { return rd16(p) << 16 | rd16(p + 2); }

static u16 checksum(const u8 *p, int n, u32 sum)
{
	for (int i = 0; i < n; i++)
		sum += i & 1 ? p[i] : p[i] << 8;
	while (sum >> 16)
		sum = (sum & 0xFFFF) + (sum >> 16);
	return ~sum;
}

/* ---- RTL8139 ---- */

static void nic_init(void)
{
	for (u32 dev = 0; dev < 32; dev++) {
		u32 at = 0x80000000u | dev << 11;

		out32(0xCF8, at);
		if (in32(0xCFC) != 0x813910EC)
			continue;
		out32(0xCF8, at | 4);
		out32(0xCFC, in32(0xCFC) | 5);		/* I/O and bus master */
		out32(0xCF8, at | 0x10);
		nic = in32(0xCFC) & ~3u;
	}
	if (!nic)
		return;
	out8(nic + 0x52, 0);				/* power on */
	out8(nic + 0x37, 0x10);				/* reset */
	for (int i = 0; i < 100000 && in8(nic + 0x37) & 0x10; i++)
		;
	for (int i = 0; i < 6; i++)
		mac[i] = in8(nic + i);
	out32(nic + 0x30, (u32)(unsigned long)RX);
	out32(nic + 0x44, 0x8F);			/* accept, no wrap */
	out8(nic + 0x37, 0x0C);				/* receive, transmit */
}

/* TX frames are built at frame(): Ethernet header, then the payload. */
static u8 *frame(void)
{
	return TX + tx_slot * 2048;
}

static void send(const u8 *dst, u16 type, int len)
{
	u8 *f = frame();

	mem(f, dst, 6);
	mem(f + 6, mac, 6);
	be16(f + 12, type);
	len += 14;
	while (len < 60)
		f[len++] = 0;
	out32(nic + 0x20 + tx_slot * 4, (u32)(unsigned long)f);
	out32(nic + 0x10 + tx_slot * 4, len);
	tx_slot = (tx_slot + 1) % 4;
}

/* ---- ARP, IPv4, UDP, TCP ---- */

static void arp(int op, const u8 *dst_mac, u32 dst_ip)
{
	static const u8 all[6] = { 255, 255, 255, 255, 255, 255 };
	u8 *p = frame() + 14;

	be32(p, 0x00010800);
	be32(p + 4, 0x06040000 | op);
	mem(p + 8, mac, 6);
	be32(p + 14, IP_ME);
	mem(p + 18, dst_mac, 6);
	be32(p + 24, dst_ip);
	send(op == 1 ? all : dst_mac, 0x0806, 28);
}

/* Sends the len bytes already at frame() + 34. */
static void ip_send(u8 proto, u32 dst, int len)
{
	u8 *p = frame() + 14;

	be32(p, 0x45000000 | (len + 20));
	be32(p + 4, 0x00004000);
	p[8] = 64, p[9] = proto;
	be16(p + 10, 0);
	be32(p + 12, IP_ME);
	be32(p + 16, dst);
	be16(p + 10, checksum(p, 20, 0));
	send(gw_mac, 0x0800, len + 20);
}

static void tcp(u8 flags, const char *data, int len)
{
	u8 *p = frame() + 34;
	int head = flags & 2 ? 24 : 20;

	be16(p, sport);
	be16(p + 2, port);
	be32(p + 4, snd);
	be32(p + 8, rcv);
	p[12] = head << 2, p[13] = flags;
	be32(p + 14, 4096u << 16);		/* window, checksum */
	be16(p + 18, 0);
	if (flags & 2)
		be32(p + 20, 0x020405B4);	/* MSS 1460 */
	mem(p + head, data, len);
	len += head;
	be16(p + 16, checksum(p, len, (IP_ME >> 16) + (IP_ME & 0xFFFF) +
			      (server >> 16) + (server & 0xFFFF) + 6 + len));
	ip_send(6, server, len);
}

static void request(void)
{
	char req[600];
	int n = put(req, "GET ", 5);

	n += put(req + n, path, 256);
	n += put(req + n, " HTTP/1.0\r\nHost: ", 32);
	n += put(req + n, host, 128);
	n += put(req + n, "\r\nUser-Agent: MinimalOS\r\n\r\n", 40);
	tcp(0x18, req, n);
}

static void dns_query(void)
{
	u8 *u = frame() + 34, *p = u + 8, *q;

	be16(p, sport);			/* id */
	be32(p + 2, 0x01000001);	/* recursion, one question */
	be32(p + 6, 0);
	be16(p + 10, 0);
	q = p + 12;
	for (const char *s = host; *s;) {
		u8 *count = q++;

		*count = 0;
		while (*s && *s != '.')
			*q++ = *s++, ++*count;
		if (*s)
			s++;
	}
	*q++ = 0;
	be32(q, 0x00010001);		/* type A, class IN */
	q += 4;
	be16(u, sport);
	be16(u + 2, 53);
	be16(u + 4, q - u);
	be16(u + 6, 0);
	ip_send(17, IP_DNS, q - u);
}

/* ---- loading a page ---- */

static void fail(const char *why)
{
	state = IDLE;
	put(status, why, sizeof status);
}

/* Sends (or repeats) what the current state is waiting an answer to. */
static void step(void)
{
	if (state == ARP)
		arp(1, gw_mac, IP_GW);
	else if (state == DNS)
		dns_query();
	else if (state == SYN)
		tcp(2, 0, 0);
	else if (state == DATA && !page_len)
		request();
}

static void go(int s)
{
	state = s;
	wait = tries = 0;
	step();
}

/* "a.b.c.d" to a number, or 0 if the host is a name. */
static u32 dotted(const char *s)
{
	u32 ip = 0, n = 0, dots = 0;

	for (; *s; s++) {
		if (*s == '.')
			ip = ip << 8 | n, n = 0, dots++;
		else if (*s >= '0' && *s <= '9')
			n = n * 10 + *s - '0';
		else
			return 0;
	}
	return dots == 3 ? ip << 8 | n : 0;
}

static void connect(void)
{
	server = dotted(host);
	if (server) {
		sport++;
		snd = 0x1000, rcv = 0;
		go(SYN);
	} else {
		go(DNS);
	}
}

static void load(const char *address)
{
	char a[256];
	int i = 0;

	put(a, address, sizeof a);	/* address may point into url */
	put(url, a, sizeof url);
	scroll = typing = page_len = 0;
	status[0] = 0;
	state = IDLE;
	if (!a[0])
		return;
	if (starts(a, "https://")) {
		fail("HTTPS n'est pas pris en charge.");
		return;
	}
	const char *s = a + (starts(a, "http://") ? 7 : 0);

	while (i < 127 && *s && *s != '/' && *s != ':')
		host[i++] = *s++;
	host[i] = 0;
	port = 0;
	if (*s == ':')
		for (s++; *s >= '0' && *s <= '9'; s++)
			port = port * 10 + *s - '0';
	if (!port)
		port = 80;
	put(path, *s == '/' ? s : "/", sizeof path);
	if (!nic)
		nic_init();
	if (!nic) {
		fail("Pas de carte réseau (RTL8139).");
		return;
	}
	put(status, "Chargement...", sizeof status);
	if (gw_mac[0])
		connect();
	else
		go(ARP);
}

/* Value of an HTTP header, or 0. */
static const char *header(const char *name)
{
	for (const char *p = page; *p; p++) {
		if (*p != '\n')
			continue;
		if (p[1] == '\r' || p[1] == '\n')
			break;
		if (starts(p + 1, name)) {
			for (p += 1; *p && *p != ':'; p++)
				;
			for (p += !!*p; *p == ' '; p++)
				;
			return p;
		}
	}
	return 0;
}

/* Makes href absolute, relative to the current page. */
static void resolve(const char *href, char *out)
{
	int n = 0;

	if (!starts(href, "http://") && !starts(href, "https://")) {
		if (starts(href, "//")) {
			n = put(out, "http:", 200);
		} else {
			n = put(out, "http://", 200);
			n += put(out + n, host, 200 - n);
			if (port != 80) {
				char num[12];

				n += put(out + n, ":", 200 - n);
				n += put(out + n, os_num(port, num), 200 - n);
			}
			if (*href != '/') {		/* same directory */
				int last = 0;

				for (int i = 0; path[i] && path[i] != '?'; i++)
					if (path[i] == '/')
						last = i;
				for (int i = 0; i <= last && n < 198; i++)
					out[n++] = path[i];
			}
		}
	}
	put(out + n, href, 200 - n);
}

static void finish(void)
{
	state = IDLE;
	status[0] = 0;
	page[page_len] = 0;
	if (page_len > 12 && page[9] == '3') {		/* redirection */
		const char *l = header("Location");
		char href[200], abs[200];
		int i = 0;

		while (l && i < 199 && (u8)l[i] > ' ')
			href[i] = l[i], i++;
		href[i] = 0;
		if (i && redirects++ < 5) {
			resolve(href, abs);
			load(abs);
		}
	}
}

static void tcp_in(const u8 *p, int len)
{
	if (len < 20 || rd16(p) != port || rd16(p + 2) != sport)
		return;
	int head = p[12] >> 4 << 2, flags = p[13];
	u32 seq = rd32(p + 4);

	if (head < 20 || head > len)
		return;
	if (flags & 4) {
		fail("Connexion refusée.");
		return;
	}
	if (state == SYN) {
		if ((flags & 0x12) != 0x12)
			return;
		rcv = seq + 1;
		snd++;
		tcp(0x10, 0, 0);
		go(DATA);
		return;
	}
	if (state != DATA)
		return;
	len -= head;
	if (seq == rcv) {
		int keep = len < PAGE_MAX - 1 - page_len ? len : PAGE_MAX - 1 - page_len;

		mem(page + page_len, p + head, keep);
		page_len += keep;
		page[page_len] = 0;
		rcv += len;
		wait = 0;
	}
	/* acknowledge (the request is implied once data arrives) */
	if (page_len) {
		char sent[600];
		int n = 4 + put(sent, path, 256) + 17 + put(sent, host, 128) + 27;

		snd = 0x1001 + n;
	}
	if (flags & 1 && rd32(p + 4) + len == rcv) {
		rcv++;
		tcp(0x11, 0, 0);
		finish();
	} else if (len) {
		tcp(0x10, 0, 0);
	}
}

static void dns_in(const u8 *p, int len)
{
	const u8 *end = p + len, *q = p + 12;

	if (state != DNS || len < 12 || rd16(p) != sport)
		return;
	while (q < end && *q)
		q += *q + 1;
	q += 5;
	for (u32 i = rd16(p + 6); i; i--) {
		while (q < end && *q && *q < 0xC0)
			q += *q + 1;
		q += q < end && *q >= 0xC0 ? 2 : 1;
		if (q + 10 > end)
			break;
		u32 type = rd16(q), size = rd16(q + 8);

		q += 10;
		if (q + size > end)
			break;
		if (type == 1 && size == 4) {
			server = rd32(q);
			sport++;
			snd = 0x1000, rcv = 0;
			go(SYN);
			return;
		}
		q += size;
	}
	fail("Adresse introuvable.");
}

static void input(const u8 *f, int len)
{
	const u8 *p = f + 14;

	if (len < 42)
		return;
	if (rd16(f + 12) == 0x0806) {
		if (rd32(p + 24) != IP_ME)
			return;
		if (p[7] == 1) {
			arp(2, p + 8, rd32(p + 14));
		} else if (state == ARP && rd32(p + 14) == IP_GW) {
			mem(gw_mac, p + 8, 6);
			connect();
		}
		return;
	}
	int head = (p[0] & 15) * 4, total = rd16(p + 2);

	if (rd16(f + 12) != 0x0800 || head < 20 || total > len - 14 || total < head + 8 ||
	    rd32(p + 16) != IP_ME)
		return;
	if (p[9] == 6 && rd32(p + 12) == server)
		tcp_in(p + head, total - head);
	else if (p[9] == 17 && rd32(p + 12) == IP_DNS && rd16(p + head) == 53)
		dns_in(p + head + 8, total - head - 8);
}

static int poll(void)
{
	int got = 0;

	for (int i = 0; nic && i < 16 && !(in8(nic + 0x37) & 1); i++, got++) {
		const u8 *p = RX + rx_off;
		int len = p[2] | p[3] << 8;

		if (!(p[0] & 1) || len < 8 || len > 1600) {	/* lost: restart */
			nic_init();
			rx_off = 0;
			break;
		}
		input(p + 4, len - 4);
		rx_off = (rx_off + len + 4 + 3) & ~3;
		out16(nic + 0x38, rx_off - 16);
		rx_off %= RXLEN;
	}
	return got;
}

/* ---- HTML ---- */

/* Next character as Latin-1, from UTF-8, Latin-1 or an entity. */
static int next_char(const char **s)
{
	static const struct { char name[8]; u8 c; } ent[] = {
		{"amp;", '&'}, {"lt;", '<'}, {"gt;", '>'}, {"quot;", '"'}, {"nbsp;", ' '},
		{"eacute;", 0xE9}, {"egrave;", 0xE8}, {"agrave;", 0xE0}, {"ccedil;", 0xE7},
	};
	const u8 *p = (const u8 *)*s;
	u32 c = *p++;

	if (c == '&') {
		if (*p == '#') {
			int hex = (p[1] | 32) == 'x';

			p += 1 + hex;
			for (c = 0; *p && *p != ';' && c < 0x110000; p++)
				c = c * (hex ? 16 : 10) +
				    (*p <= '9' ? *p - '0' : (*p | 32) - 'a' + 10);
			p += *p == ';';
		} else {
			for (unsigned i = 0; i < sizeof ent / sizeof *ent; i++)
				if (starts((const char *)p, ent[i].name)) {
					c = ent[i].c;
					while (*p++ != ';')
						;
					break;
				}
		}
	} else if (c >= 0xC0 && (*p & 0xC0) == 0x80) {
		int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;

		c &= 0x3F >> more;
		while (more-- && (*p & 0xC0) == 0x80)
			c = c << 6 | (*p++ & 63);
	}
	*s = (const char *)p;
	if (c == 0x2018 || c == 0x2019)
		return '\'';
	if (c == 0x201C || c == 0x201D)
		return '"';
	if (c == 0x2013 || c == 0x2014)
		return '-';
	return c < 256 ? c : '?';
}

static int tag(const char *p, const char *name)
{
	while (*name)
		if ((*p++ | 32) != *name++)
			return 0;
	return !((*p | 32) >= 'a' && (*p | 32) <= 'z');
}

static void render(const Os *os, const char *s)
{
	int x = 16, y = BAR + 10 - scroll, start = y, big = 0, href = -1;
	char word[128], target[200];
	int n = 0, space = 0;

	links = 0;
	for (;;) {
		int c = *s, brk = 0;

		if (c == '<' || (u8)c <= ' ' || n > 120) {	/* end of a word */
			if (n) {
				word[n] = 0;
				int w = os->text(0, -99, word, 0);
				u32 ink = href >= 0 ? 0x1D6FD0 : big ? 0x1F2430 : 0x3A3F4C;

				if (x > 16 && x + space * 4 + w > os->w - 24)
					x = 16, y += 20, space = 0;
				x += space * 4;
				os->text(x, y, word, ink);
				if (big)
					os->text(x + 1, y, word, ink);	/* bold */
				if (href >= 0 && links < 64) {
					os->box(x, y + 16, w, 1, 0, ink);
					link[links].x = x, link[links].y = y;
					link[links].w = w;
					put(link[links++].href, target, 200);
				}
				x += w;
				n = space = 0;
			}
		}
		if (!c)
			break;
		if (c == '<') {
			const char *t = s + 1, *e;
			int closing = *t == '/';

			t += closing;
			for (e = t; *e && *e != '>'; e++)
				;
			if (!closing && (tag(t, "script") || tag(t, "style") ||
					 tag(t, "title"))) {
				const char *name = tag(t, "script") ? "</script" :
						   tag(t, "style") ? "</style" : "</title";

				while (*e && !starts(e, name))
					e++;
				while (*e && *e != '>')
					e++;
			} else if (starts(t, "!--")) {
				for (e = t; *e && !starts(e, "-->"); e++)
					;
				e += *e ? 2 : 0;
			} else if (tag(t, "a")) {
				href = -1;
				for (const char *a = t; !closing && a < e; a++)
					if (starts(a, "href=")) {
						char raw[200];
						int q = a[5] == '"' || a[5] == '\'' ? a[5] : 0, i = 0;

						for (a += 5 + !!q; i < 199 && *a &&
						     (q ? *a != q : (u8)*a > ' ' && *a != '>'); )
							raw[i++] = next_char(&a);
						raw[i] = 0;
						resolve(raw, target);
						href = 0;
						break;
					}
			} else if (((t[0] | 32) == 'h' && t[1] >= '1' && t[1] <= '6')) {
				big = !closing;
				brk = 30;
			} else if (tag(t, "p") || tag(t, "ul") || tag(t, "ol")) {
				brk = 28;
			} else if (tag(t, "br") || tag(t, "div") || tag(t, "tr") ||
				   tag(t, "li") || tag(t, "hr")) {
				brk = 20;
			}
			if (brk && y > start) {
				if (x > 16)
					x = 16, y += 20;
				if (brk > 20)
					y += brk - 20;
			}
			if (brk)
				start = y - 1, x = 16;
			if (!closing && tag(t, "li"))
				os->text(x, y, "·", 0x3A3F4C), x += 12;
			s = *e ? e + 1 : e;
			continue;
		}
		if ((u8)c <= ' ') {
			space = x > 16;
			s++;
			continue;
		}
		c = next_char(&s);
		if (c == ' ') {		/* &nbsp; */
			space = 1;
		} else if (c < 128) {
			word[n++] = c;
		} else {
			word[n++] = 0xC0 | c >> 6;
			word[n++] = 0x80 | (c & 63);
		}
	}
	height = y + scroll - BAR + 30;
}

/* Page body: after the HTTP headers. */
static const char *body(void)
{
	for (const char *p = page; *p; p++)
		if (*p == '\n' && (p[1] == '\n' || (p[1] == '\r' && p[2] == '\n')))
			return p + 2 + (p[1] == '\r');
	return page;
}

/* ---- window ---- */

static void draw(const Os *os)
{
	os->box(0, 0, os->w, os->h, 0, 0xF7F8FA);
	if (!url[0])
		render(os, home);
	else if (state == IDLE && !status[0])
		render(os, body());
	else
		os->text(16, BAR + 16, status, 0x3A3F4C);

	if (height > os->h - BAR) {		/* scroll bar */
		int view = os->h - BAR, thumb = view * view / height + 8;

		os->box(os->w - 10, BAR + scroll * view / height, 6, thumb, 3, 0xA8ADBD);
	}
	os->box(0, 0, os->w, BAR, 0, 0x2A2E3B);
	os->box(8, 7, 26, 26, 8, 0x3A3F52);
	os->text(17, 12, "«", 0xFFFFFF);
	os->box(40, 7, 26, 26, 13, 0x3A3F52);
	os->box(48, 15, 10, 10, 5, 0xFFFFFF);		/* reload */
	os->box(51, 18, 4, 4, 2, 0x3A3F52);
	os->box(72, 7, os->w - 80, 26, 13, typing ? 0x3DAEE9 : 0x14161F);
	os->box(74, 9, os->w - 84, 22, 11, 0x14161F);
	int end = os->text(86, 12, url[0] ? url : "Entrez une adresse", url[0] ? 0xE6E9F0 : 0x8A90A6);

	if (typing)
		os->box(url[0] ? end + 1 : 86, 12, 1, 16, 0, 0x3DAEE9);
}

static void scroll_to(const Os *os, int to)
{
	int max = height - (os->h - BAR);

	scroll = to > max ? max : to;
	if (scroll < 0)
		scroll = 0;
}

static void navigate(const char *to)
{
	put(previous, url, sizeof previous);
	redirects = 0;
	load(to);
}

APP("Navigateur", ICON_WEB, 640, 460, APP_RESIZABLE)
{
	if (ev == EV_TICK) {
		if (poll())
			os->redraw();
		if (state != IDLE && ++wait > 72) {	/* 2 s without progress */
			wait = 0;
			if (++tries > 4)
				fail("Pas de réponse du serveur.");
			else
				step();
			os->redraw();
		}
	} else if (ev == EV_KEY) {
		int n = 0;

		while (url[n])
			n++;
		if (a == KEY_UP)
			scroll_to(os, scroll - 60);
		else if (a == KEY_DOWN)
			scroll_to(os, scroll + 60);
		else if (a == '\n')
			navigate(url);
		else if (a == '\b' || ((u8)a > ' ' && (u8)a < 127)) {
			if (!typing) {		/* first key replaces the address */
				put(previous, url, sizeof previous);
				url[0] = n = 0;
				typing = 1;
				put(status, "Entrée pour ouvrir", sizeof status);
				state = IDLE;
			}
			if (a == '\b' && n)
				url[n - 1] = 0;
			else if (a != '\b' && n < 254)
				url[n] = a, url[n + 1] = 0;
		}
	} else if (ev == EV_CLICK) {
		if (b < BAR) {
			if (a < 36)
				navigate(previous);
			else if (a < 70)
				load(url);
		} else if (!typing) {
			for (int i = 0; i < links; i++)
				if (a >= link[i].x && a < link[i].x + link[i].w &&
				    b >= link[i].y && b < link[i].y + 18) {
					char to[200];

					put(to, link[i].href, sizeof to);
					navigate(to);
					break;
				}
		}
	} else if (ev == EV_DRAG && a > os->w - 24) {
		scroll_to(os, (b - BAR) * height / (os->h - BAR) - (os->h - BAR) / 2);
	} else if (ev == EV_DRAW) {
		draw(os);
	}
}
