/* pstack PID: print the call chain of every thread of a running aarch64 process (module+offset). */
#define _GNU_SOURCE
#include <dirent.h>
#include <elf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ptrace.h>
#include <sys/uio.h>
#include <sys/user.h>
#include <sys/wait.h>
static struct { unsigned long a, b, off; char n[200]; } *m; static int nm;
static void show(unsigned long pc)
{
	for (int i = 0; i < nm; i++) if (pc >= m[i].a && pc < m[i].b) {
		unsigned long base = m[i].a - m[i].off;
		for (int k = 0; k < nm; k++) if (!strcmp(m[k].n, m[i].n) && !m[k].off) { base = m[k].a; if (m[k].a > pc) continue; break; }
		printf("   %s+0x%lx\n", m[i].n, pc - base); return;
	}
	printf("   0x%lx\n", pc);
}
int main(int c, char **v)
{
	char p[300], l[600]; int pid = atoi(v[1]);
	m = malloc(20000 * sizeof *m);
	snprintf(p, 300, "/proc/%d/maps", pid); FILE *f = fopen(p, "r"); if (!f) return 1;
	while (fgets(l, 600, f) && nm < 20000) { char perm[8], n[300] = ""; unsigned long a, b, o; if (sscanf(l, "%lx-%lx %7s %lx %*s %*s %299s", &a, &b, perm, &o, n) >= 4 && n[0] == '/') { m[nm].a = a; m[nm].b = b; m[nm].off = o; snprintf(m[nm++].n, 200, "%s", n); } }
	snprintf(p, 300, "/proc/%d/task", pid); DIR *d = opendir(p); struct dirent *e;
	while ((e = readdir(d))) {
		int t = atoi(e->d_name); if (!t) continue;
		if (ptrace(PTRACE_ATTACH, t, 0, 0)) { perror("attach"); continue; }
		waitpid(t, NULL, __WALL);
		struct user_regs_struct r; struct iovec io = { &r, sizeof r }; ptrace(PTRACE_GETREGSET, t, NT_PRSTATUS, &io);
		char comm[64] = ""; snprintf(p, 300, "/proc/%d/comm", t); FILE *g = fopen(p, "r"); if (g) { fgets(comm, 64, g); fclose(g); }
		printf("thread %d %s", t, comm); show(r.pc); printf("  lr"); show(r.regs[30]);
		unsigned long fp = r.regs[29];
		for (int i = 0; i < 25 && fp; i++) { unsigned long s[2]; struct iovec x = { s, 16 }, y = { (void *)fp, 16 }; if (process_vm_readv(pid, &x, 1, &y, 1, 0) != 16) break; show(s[1]); if (s[0] <= fp) break; fp = s[0]; }
		ptrace(PTRACE_DETACH, t, 0, 0);
	}
	return 0;
}
