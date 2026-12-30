// LV2 wrapper for effects whose authors never made an LV2 version.
// An adapter fills in an Info table and a class; this file turns them into a
// plugin, and writes the plugin's TTL from the same table (see ttlgen.c).
//
//   struct Fx {
//     static const lv2wrap::Info info;
//     static constexpr int MAX = 256;                  // largest n given to run()
//     Fx(double rate);                                 // allocate everything here
//     void run(const float *const *in, float *const *out, const float *p, int n, lv2wrap::Host &h);
//   };                                                 // in[] never aliases out[]
//   LV2WRAP(Fx)
//
// Something learned while playing can be kept with the pedalboard: add a trivially copyable
// "struct State", "void save(State &) const" and "void load(const State &)". Both are called
// outside the audio thread, possibly during run().
//
// p[] holds the parameters in table order, clamped to their ranges.
// SPDX-License-Identifier: ISC
#pragma once
#include <lv2/atom/atom.h>
#include <lv2/atom/util.h>
#include <lv2/core/lv2.h>
#include <lv2/state/state.h>
#include <lv2/time/time.h>
#include <lv2/urid/urid.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace lv2wrap {

enum Kind { Knob, Log, Int, Toggle, Trigger, Menu };
struct Param {
	const char *symbol, *name;
	Kind kind;
	float def, lo, hi;
	const char *unit;       // units: name (db, hz, ms, s, pc, semitone12TET, bpm) or nullptr
	const char *options;    // Menu: "First|Second|Third", numbered from lo
	const char *comment;
};
struct Preset { const char *name; std::vector<std::pair<const char *, float>> values; };
struct Info {
	const char *uri, *name, *cls, *author, *homepage, *licence, *about;
	int ins, outs;
	std::vector<const char *> audio;     // names of the inputs, then the outputs
	bool tempo, latency;
	std::vector<Param> params;
	std::vector<Preset> presets;
};
struct Host {
	double rate = 48000, bpm = 120, beat = -1;  // beat: position in quarter-ish beats, or -1
	int num = 4, den = 4;
	bool playing = false, started = false, tempoKnown = false, moved = false;
	int latency = 0;
};

// Denormals cost a lot and nothing here needs them.
struct Flush {
#ifdef __aarch64__
	uint64_t old;
	Flush() { asm volatile("mrs %0, fpcr" : "=r"(old)); asm volatile("msr fpcr, %0" : : "r"(old | (1u << 24))); }
	~Flush() { asm volatile("msr fpcr, %0" : : "r"(old)); }
#endif
};

struct Uris {
	LV2_URID seq, object, blank, pos, bpm, bpb, unit, speed, barbeat, bar, f, d, i, l;
	explicit Uris(const LV2_Feature *const *fs) {
		std::memset(this, 0, sizeof *this);
		LV2_URID_Map *m = nullptr;
		for (; fs && *fs; ++fs) if (!std::strcmp((*fs)->URI, LV2_URID__map)) m = (LV2_URID_Map *)(*fs)->data;
		if (!m) return;
		auto u = [m](const char *s) { return m->map(m->handle, s); };
		seq = u(LV2_ATOM__Sequence); object = u(LV2_ATOM__Object); blank = u(LV2_ATOM__Blank);
		pos = u(LV2_TIME__Position); bpm = u(LV2_TIME__beatsPerMinute); bpb = u(LV2_TIME__beatsPerBar);
		unit = u(LV2_TIME__beatUnit); speed = u(LV2_TIME__speed); barbeat = u(LV2_TIME__barBeat); bar = u(LV2_TIME__bar);
		f = u(LV2_ATOM__Float); d = u(LV2_ATOM__Double); i = u(LV2_ATOM__Int); l = u(LV2_ATOM__Long);
	}
	bool num(const LV2_Atom *a, double &v) const {
		if (!a) return false;
		if (a->type == f) v = ((const LV2_Atom_Float *)a)->body;
		else if (a->type == d) v = ((const LV2_Atom_Double *)a)->body;
		else if (a->type == i) v = ((const LV2_Atom_Int *)a)->body;
		else if (a->type == l) v = (double)((const LV2_Atom_Long *)a)->body;
		else return false;
		return std::isfinite(v);
	}
	void read(const LV2_Atom_Sequence *s, Host &h) const {
		if (!s || !seq || s->atom.type != seq) return;
		LV2_ATOM_SEQUENCE_FOREACH(s, ev) {
			if (ev->body.type != object && ev->body.type != blank) continue;
			const LV2_Atom_Object *o = (const LV2_Atom_Object *)&ev->body;
			if (o->body.otype != pos) continue;
			const LV2_Atom *a[6] = {};
			lv2_atom_object_get(o, bpm, &a[0], bpb, &a[1], unit, &a[2], speed, &a[3], barbeat, &a[4], bar, &a[5], 0);
			double v;
			if (num(a[0], v) && v > 0) { h.bpm = std::clamp(v, 10.0, 1000.0); h.tempoKnown = true; }
			if (num(a[1], v) && v >= 1) h.num = (int)std::min(v, 64.0);
			if (num(a[2], v) && v >= 1) h.den = (int)std::min(v, 64.0);
			if (num(a[3], v)) { bool p = v > 0; h.started |= p && !h.playing; h.playing = p; }
			double bb, bn = 0;
			if (num(a[4], bb)) { num(a[5], bn); h.beat = std::max(0.0, bn * h.num + bb); h.moved = true; }
		}
	}
};

template <class Fx> concept HasState = requires { typename Fx::State; };

template <class Fx> struct Plugin {
	LV2_URID_Map *map = nullptr;
	Uris uris;
	Host host;
	std::vector<float *> port;
	const LV2_Atom_Sequence *events = nullptr;
	std::vector<float> values;
	std::vector<std::vector<float>> inbuf;
	std::vector<const float *> ip;
	std::vector<float *> op;
	std::unique_ptr<Fx> fx;

	static int nports() { const Info &i = Fx::info; return i.ins + i.outs + (int)i.params.size() + i.tempo + i.latency; }

	Plugin(double rate, const LV2_Feature *const *f) : uris(f) {
		const Info &i = Fx::info;
		for (; f && *f; ++f) if (!std::strcmp((*f)->URI, LV2_URID__map)) map = (LV2_URID_Map *)(*f)->data;
		host.rate = rate;
		port.assign(nports(), nullptr);
		values.assign(i.params.size() + 1, 0.f);
		inbuf.assign(i.ins, std::vector<float>(Fx::MAX));
		ip.resize(i.ins);
		op.resize(i.outs);
		for (int c = 0; c < i.ins; c++) ip[c] = inbuf[c].data();
		fx = std::make_unique<Fx>(rate);
	}
	void run(uint32_t total) {
		const Info &i = Fx::info;
		const int np = (int)i.params.size(), a = i.ins + i.outs;
		Flush flush;
		for (int k = 0; k < np; k++) {
			const Param &q = i.params[k];
			float v = port[a + k] ? *port[a + k] : q.def;
			if (!std::isfinite(v)) v = q.def;
			v = std::clamp(v, q.lo, q.hi);
			if (q.kind == Int || q.kind == Menu) v = std::round(v);
			if (q.kind == Toggle || q.kind == Trigger) v = v >= 0.5f;
			values[k] = v;
		}
		if (i.tempo) uris.read(events, host);
		for (uint32_t at = 0; at < total;) {
			const int n = (int)std::min<uint32_t>(total - at, Fx::MAX);
			for (int c = 0; c < i.ins; c++) {
				const float *s = port[c] + at;
				float *d = inbuf[c].data();
				for (int k = 0; k < n; k++) d[k] = std::fabs(s[k]) < 64.f ? s[k] : 0.f;   // also drops NaN
			}
			for (int c = 0; c < i.outs; c++) op[c] = port[i.ins + c] + at;
			fx->run(ip.data(), op.data(), values.data(), n, host);
			host.started = host.moved = false;
			if (host.playing && host.beat >= 0) host.beat += n * host.bpm / (60.0 * host.rate);
			at += n;
		}
		if (i.latency) if (float *l = port[a + np + i.tempo]) *l = (float)host.latency;
	}

	static LV2_Handle instantiate(const LV2_Descriptor *, double rate, const char *, const LV2_Feature *const *f) {
		try { return new Plugin(rate, f); } catch (...) { return nullptr; }
	}
	static void connect(LV2_Handle h, uint32_t p, void *d) {
		auto *s = (Plugin *)h;
		const Info &i = Fx::info;
		if (p >= s->port.size()) return;
		if (i.tempo && p == (uint32_t)(i.ins + i.outs + i.params.size())) s->events = (const LV2_Atom_Sequence *)d;
		else s->port[p] = (float *)d;
	}
	static void process(LV2_Handle h, uint32_t n) { ((Plugin *)h)->run(n); }
	static void cleanup(LV2_Handle h) { delete (Plugin *)h; }
	static LV2_State_Status save(LV2_Handle h, LV2_State_Store_Function store, LV2_State_Handle sh, uint32_t, const LV2_Feature *const *) {
		auto *s = (Plugin *)h;
		if constexpr (HasState<Fx>) if (s->map) {
			typename Fx::State st {};
			s->fx->save(st);
			return store(sh, s->map->map(s->map->handle, (std::string(Fx::info.uri) + "-state").c_str()), &st, sizeof st,
				s->map->map(s->map->handle, LV2_ATOM__Chunk), LV2_STATE_IS_POD);
		}
		return LV2_STATE_ERR_UNKNOWN;
	}
	static LV2_State_Status restore(LV2_Handle h, LV2_State_Retrieve_Function get, LV2_State_Handle sh, uint32_t, const LV2_Feature *const *) {
		auto *s = (Plugin *)h;
		if constexpr (HasState<Fx>) if (s->map) {
			size_t n = 0;
			uint32_t type = 0, flags = 0;
			const void *p = get(sh, s->map->map(s->map->handle, (std::string(Fx::info.uri) + "-state").c_str()), &n, &type, &flags);
			if (!p) return LV2_STATE_ERR_NO_PROPERTY;
			typename Fx::State st;
			if (n != sizeof st) return LV2_STATE_ERR_BAD_TYPE;
			std::memcpy(&st, p, n);
			s->fx->load(st);
			return LV2_STATE_SUCCESS;
		}
		return LV2_STATE_ERR_UNKNOWN;
	}
	static const void *extension(const char *uri) {
		static const LV2_State_Interface st = { save, restore };
		return HasState<Fx> && !std::strcmp(uri, LV2_STATE__interface) ? &st : nullptr;
	}
	static const LV2_Descriptor *descriptor() {
		static const LV2_Descriptor d = { Fx::info.uri, instantiate, connect, nullptr, process, nullptr, cleanup, extension };
		return &d;
	}
};

inline std::string quote(const char *s) {
	std::string r = "\"";
	for (; *s; ++s) { if (*s == '"' || *s == '\\') r += '\\'; if (*s == '\n') r += "\\n"; else r += *s; }
	return r + "\"";
}
inline std::string num(double v) {
	char b[40];
	std::snprintf(b, sizeof b, "%.7g", v);
	if (!std::strpbrk(b, ".e")) std::strcat(b, ".0");
	return b;
}

inline int write_ttl(const Info &i, const char *so, const char *dir, bool state) {
	const std::string d = std::string(dir) + "/", base = std::string(so).substr(0, std::string(so).find('.'));
	const char *pre = "@prefix atom: <http://lv2plug.in/ns/ext/atom#> .\n@prefix doap: <http://usefulinc.com/ns/doap#> .\n"
		"@prefix foaf: <http://xmlns.com/foaf/0.1/> .\n@prefix lv2: <http://lv2plug.in/ns/lv2core#> .\n"
		"@prefix pprops: <http://lv2plug.in/ns/ext/port-props#> .\n@prefix pset: <http://lv2plug.in/ns/ext/presets#> .\n"
		"@prefix rdf: <http://www.w3.org/1999/02/22-rdf-syntax-ns#> .\n@prefix rdfs: <http://www.w3.org/2000/01/rdf-schema#> .\n"
		"@prefix state: <http://lv2plug.in/ns/ext/state#> .\n@prefix time: <http://lv2plug.in/ns/ext/time#> .\n@prefix units: <http://lv2plug.in/ns/extensions/units#> .\n"
		"@prefix urid: <http://lv2plug.in/ns/ext/urid#> .\n\n";
	std::string m = pre, t = pre;
	m += std::string("<") + i.uri + ">\n\ta lv2:Plugin ;\n\tlv2:binary <" + so + "> ;\n\trdfs:seeAlso <" + base + ".ttl> .\n";
	t += std::string("<") + i.uri + ">\n\ta lv2:Plugin" + (*i.cls ? std::string(", lv2:") + i.cls : "") + " ;\n\tdoap:name " + quote(i.name) +
		" ;\n\tdoap:license <" + i.licence + "> ;\n\tdoap:homepage <" + i.homepage + "> ;\n\tdoap:maintainer [ foaf:name " + quote(i.author) +
		" ; foaf:homepage <" + i.homepage + "> ] ;\n\tlv2:minorVersion 1 ;\n\tlv2:microVersion 0 ;\n\trdfs:comment " + quote(i.about) +
		" ;\n\tlv2:optionalFeature lv2:hardRTCapable" + (i.tempo || state ? " ;\n\tlv2:requiredFeature urid:map" : "") + (state ? " ;\n\tlv2:extensionData state:interface" : "") + " ;\n\tlv2:port";
	int n = 0;
	auto open = [&](const std::string &type, const std::string &sym, const std::string &name) {
		t += std::string(n ? " ,\n\t" : " ") + "[\n\t\ta " + type + " ;\n\t\tlv2:index " + std::to_string(n) + " ;\n\t\tlv2:symbol \"" + sym + "\" ;\n\t\tlv2:name " + quote(name.c_str());
		n++;
	};
	for (int c = 0; c < i.ins + i.outs; c++) {
		const bool in = c < i.ins;
		const int k = in ? c : c - i.ins;
		open(in ? "lv2:InputPort, lv2:AudioPort" : "lv2:OutputPort, lv2:AudioPort", (in ? "in" : "out") + std::to_string(k + 1),
			c < (int)i.audio.size() ? i.audio[c] : (in ? "In " : "Out ") + std::to_string(k + 1));
		t += "\n\t]";
	}
	for (const Param &p : i.params) {
		open("lv2:InputPort, lv2:ControlPort", p.symbol, p.name);
		t += " ;\n\t\tlv2:default " + num(p.def) + " ;\n\t\tlv2:minimum " + num(p.lo) + " ;\n\t\tlv2:maximum " + num(p.hi);
		if (p.kind == Log) t += " ;\n\t\tlv2:portProperty pprops:logarithmic";
		if (p.kind == Int) t += " ;\n\t\tlv2:portProperty lv2:integer";
		if (p.kind == Toggle) t += " ;\n\t\tlv2:portProperty lv2:toggled, lv2:integer";
		if (p.kind == Trigger) t += " ;\n\t\tlv2:portProperty lv2:toggled, lv2:integer, pprops:trigger";
		if (p.kind == Menu) {
			t += " ;\n\t\tlv2:portProperty lv2:enumeration, lv2:integer";
			std::string o = p.options;
			int v = (int)p.lo;
			for (size_t at = 0; at <= o.size(); v++) {
				size_t e = std::min(o.find('|', at), o.size());
				t += " ;\n\t\tlv2:scalePoint [ rdfs:label " + quote(o.substr(at, e - at).c_str()) + " ; rdf:value " + std::to_string(v) + " ]";
				at = e + 1;
			}
			if (v - 1 != (int)p.hi) { std::fprintf(stderr, "%s: %s has %d options, range ends at %g\n", i.name, p.symbol, v, p.hi); return 1; }
		}
		if (p.unit) t += std::string(" ;\n\t\tunits:unit units:") + p.unit;
		if (p.comment) t += " ;\n\t\trdfs:comment " + quote(p.comment);
		if (!(p.lo <= p.def && p.def <= p.hi && p.lo < p.hi) || (p.kind == Log && p.lo <= 0)) { std::fprintf(stderr, "%s: %s has a bad range\n", i.name, p.symbol); return 1; }
		t += "\n\t]";
	}
	if (i.tempo) {
		open("lv2:InputPort, atom:AtomPort", "events", "Host tempo");
		t += " ;\n\t\tatom:bufferType atom:Sequence ;\n\t\tatom:supports time:Position ;\n\t\tlv2:designation lv2:control ;\n\t\tlv2:portProperty lv2:connectionOptional\n\t]";
	}
	if (i.latency) {
		open("lv2:OutputPort, lv2:ControlPort", "latency", "Latency");
		t += " ;\n\t\tlv2:designation lv2:latency ;\n\t\tlv2:portProperty lv2:reportsLatency, lv2:integer ;\n\t\tunits:unit units:frame ;\n\t\tlv2:minimum 0 ;\n\t\tlv2:maximum 192000\n\t]";
	}
	t += " .\n";
	if (!i.presets.empty()) {
		std::string q = pre;
		int k = 0;
		for (const Preset &p : i.presets) {
			const std::string u = std::string(i.uri) + (std::strchr(i.uri, '#') ? "-preset" : "#preset") + std::to_string(++k);
			m += "\n<" + u + ">\n\ta pset:Preset ;\n\tlv2:appliesTo <" + i.uri + "> ;\n\trdfs:label " + quote(p.name) + " ;\n\trdfs:seeAlso <presets.ttl> .\n";
			q += "<" + u + ">\n\ta pset:Preset ;\n\tlv2:appliesTo <" + i.uri + "> ;\n\trdfs:label " + quote(p.name) + " ;\n\tlv2:port";
			for (auto &v : p.values) if (std::none_of(i.params.begin(), i.params.end(), [&](const Param &x) { return !std::strcmp(x.symbol, v.first); })) {
				std::fprintf(stderr, "%s: preset %s sets unknown %s\n", i.name, p.name, v.first); return 1;
			}
			bool first = true;
			for (const Param &x : i.params) {
				if (x.kind == Trigger) continue;
				float v = x.def;
				for (auto &y : p.values) if (!std::strcmp(y.first, x.symbol)) v = y.second;
				if (v < x.lo || v > x.hi) { std::fprintf(stderr, "%s: preset %s: %s out of range\n", i.name, p.name, x.symbol); return 1; }
				q += std::string(first ? " " : " ,\n\t") + "[ lv2:symbol \"" + x.symbol + "\" ; pset:value " + num(v) + " ]";
				first = false;
			}
			q += " .\n\n";
		}
		FILE *f = std::fopen((d + "presets.ttl").c_str(), "w");
		if (!f || std::fputs(q.c_str(), f) < 0 || std::fclose(f)) return 1;
	}
	FILE *f = std::fopen((d + "manifest.ttl").c_str(), "w");
	if (!f || std::fputs(m.c_str(), f) < 0 || std::fclose(f)) return 1;
	f = std::fopen((d + base + ".ttl").c_str(), "w");
	return !f || std::fputs(t.c_str(), f) < 0 || std::fclose(f);
}

}  // namespace lv2wrap

#define LV2WRAP(Fx) \
	extern "C" LV2_SYMBOL_EXPORT const LV2_Descriptor *lv2_descriptor(uint32_t i) { return i ? nullptr : lv2wrap::Plugin<Fx>::descriptor(); } \
	extern "C" LV2_SYMBOL_EXPORT int lv2wrap_write_ttl(const char *so, const char *dir) { return lv2wrap::write_ttl(Fx::info, so, dir, lv2wrap::HasState<Fx>); }
