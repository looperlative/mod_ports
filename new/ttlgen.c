/* ttlgen BUNDLE NAME.so: have a plugin built with lv2wrap.hpp write its own TTL. Runs under qemu at build time. */
#include <dlfcn.h>
#include <stdio.h>
int main(int c, char **v) {
	char p[4096];
	if (c != 3) return 2;
	snprintf(p, sizeof p, "%s/%s", v[1], v[2]);
	void *h = dlopen(p, RTLD_NOW);
	int (*f)(const char *, const char *) = h ? (int (*)(const char *, const char *))dlsym(h, "lv2wrap_write_ttl") : 0;
	if (!f) { fprintf(stderr, "%s\n", dlerror()); return 1; }
	return f(v[2], v[1]);
}
