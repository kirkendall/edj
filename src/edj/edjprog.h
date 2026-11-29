/* edjprog.h */

extern int interactive;
extern edjcontext_t *context;

void interact(edjcontext_t **contextref, edjcmd_t *initcmd);
void batch(edjcontext_t **contextref, edjcmd_t *initcmd);
void edjcmds(void);
char *save_config(void);
void load_config(void);
void format_usage(void);
void color_usage(void);
void debug_usage(void);
void edjprog_run(edjcmd_t *jc, edjcontext_t **refcontext);
void edjprog_repl_hook(const char *pluginname, int priority, void (*repl)(edjcontext_t *));

/* in getopt.c */
int edjprog_getopt(const char *script, int argc, char **argv, int first, edjcontext_t *context);
void edjprog_getopt_def(char *argstr);
