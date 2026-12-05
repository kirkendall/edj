#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <ctype.h>
#include <assert.h>
#include <edj.h>
#include "edjprog.h"


typedef struct opt_s {
	struct opt_s *next;
	char *shortname;/* short name of the option without "-" */
	char *longname; /* long name of the option without "--" or "=" */
	char *arg;	/* name of argument, or NULL if none.  "#" number */
	char *desc;	/* one-line description of the option */
} opt_t;

static char *scriptname;/* name of the script (for the usage message) */
opt_t *options, *optend;/* List of options */
static char *desc;	/* multi-line description */
static int namevalue;	/* is name=value allowed? */
static int usefiles;	/* are filenames allowed? */
static char *version;	/* version number (of the script, not edj) */
static char *license;	/* multi-line copyright/license text */

/* Output a usage message, possibly with an error, and then quit */
static void script_usage(char *error)
{
	int	width, widest;
	opt_t	*opt;

	/* One-line summary */
	printf("usage: %s", scriptname ? scriptname : "scriptNameHere");
	if (options)
		fputs(" [options]", stdout);
	if (namevalue)
		fputs(" [name=value...]", stdout);
	if (usefiles)
		fputs(" [files...]", stdout);
	putchar('\n');

	/* List of options.  First, find the column widths, then output */
	widest = 0;
	for (opt = options; opt; opt = opt->next) {
		if (opt->shortname) {
			width = 2;
			if (opt->arg)
				width += strlen(opt->arg);
		} else {
			width = 2 + strlen(opt->longname);
			if (opt->arg)
				width += 1 + strlen(opt->arg);
		}
		if (width > widest)
			widest = width;
	}
	for (opt = options; opt; opt = opt->next) {
		if (opt->shortname) {
			if (opt->arg) {
				printf("  -%s%-*s %s\n", opt->shortname, widest - 2, opt->arg, opt->desc);
				if (opt->longname)
					printf("  --%s=%s\n", opt->longname, opt->arg);
			} else {
				printf("  -%-*s %s\n", widest - 1, opt->shortname, opt->desc);
				if (opt->longname)
					printf("  --%s\n", opt->longname);
			}
		} else {
			if (opt->arg)
				printf("  --%s=%-*s %s\n", opt->longname, (int)(widest - strlen(opt->longname) - 3), opt->arg, opt->desc);
			else
				printf("  --%-*s %s\n", width - 2, opt->longname, opt->desc);
		}
	}

	/* Long descriptive text (includes '\n' at the end) */
	if (desc)
		fputs(desc, stdout);

	/* Error message */
	if (error) {
		fflush(stdout);
		fputs(error, stderr);
		putc('\n', stderr);
	}
}

/* Output the version number, and quit */
static void script_version(void)
{
	
	fputs(scriptname ? scriptname : "scriptNameHere", stdout);
	if (version) {
		putchar(' ');
		fputs(version, stdout);
	}
	if (license) {
		putchar(' ');
		fputs(license, stdout); /* license includes its own newline */
	} else {
		putchar('\n');
	}
}

/* Count non-whitespace chars */
static size_t wordlen(const char *str, char other)
{
	size_t len;
	for (len = 0; str[len] && !isspace(str[len]) && str[len] != other; len++) {
	}
	return len;
}


/* Store the value of an option.  If the option has both short and long names,
 * then save the value for both of them.  The value is passed to this function
 * as a string, but is converted to the appropriate type of edj_t value.
 *
 * Returns 0 on success.  If the value is invalid (e.g. a non-number where a
 * number is expected) then an error is output and it returns 1.
 */
static int option_value(edjcontext_t *context, opt_t *option, const char *str)
{
	edj_t	*opt, *val;
	size_t	len;
	char	errbuf[200];

	/* Find the "opt" value in the context */
	opt = edj_context_by_key(context, "opt", NULL);
	assert(opt != NULL && opt->type == EDJ_OBJECT);

	/* Convert it to the appropriate type of edj_t */
	if (!option->arg) {
		/* No argument to this option, so it's boolean */
		val = edj_boolean(1);
	} else if (*option->arg == '#') {
		/* Number, convert to binary */
		if (*str == '-')
			len = strspn(str + 1, "0123456789") + 1;
		else
			len = strspn(str, "0123456789");
		if (str[len] && strchr("Ee.", str[len]))
			val = edj_from_double(atof(str));
		else if (str[len]) {
			if (option->shortname && option->longname)
				snprintf(errbuf, sizeof errbuf, "Invalid number for -%s or --%s", option->shortname, option->longname);
			else if (option->shortname)
				snprintf(errbuf, sizeof errbuf, "Invalid number for -%s", option->shortname);
			else
				snprintf(errbuf, sizeof errbuf, "Invalid number for --%s", option->longname);
			script_usage(errbuf);
			return 1;
		} else if (len >= 10)
			val = edj_number(str, -1);
		else
			val = edj_from_int(atoi(str));
	} else {
		/* Must be a string */
		val = edj_string(str, -1);
	}

	/* Assign it.  If assigning to both short and long names, then use
	 * a copy for one of them.
	 */
	if (option->shortname) {
		edj_append(opt, edj_key(option->shortname, val));
		if (option->longname)
			edj_append(opt, edj_key(option->longname, edj_copy(val)));
	} else {
		edj_append(opt, edj_key(option->longname, val));
	}
	return 0;
}

/* Process a script's options.  "first" is the index of the script name.
 * Returns index of first data file, or argc if there are none, or 0 if
 * edj should exit immediately.
 */
int edjprog_getopt(const char *script, int argc, char **argv, int next, edjcontext_t *context)
{
	int	arg, letter;
	opt_t	*opt;
	char	errbuf[200];
	edj_t	*global, *args, *edjargv;
	char	*name, *value;

	/* Save the script name */
	if (script) {
		scriptname = strrchr(script, '/');
		if (scriptname)
			scriptname++;
		else
			scriptname = (char *)script;
	} else
		scriptname = "noScript";

	/* Copy the argv array into an edj_t array */
	global = edj_context_by_key(context, "global", NULL);
	edjargv = edj_by_key(global, "argv");
	assert(edjargv && edjargv->type == EDJ_ARRAY);
	edj_append(edjargv, edj_string(scriptname, -1));
	for (arg = next; arg < argc; arg++)
		edj_append(edjargv, edj_string(argv[arg], -1));

	/* Some special options.  These should work even without a "getopt"
	 * command specifying other options.
	 */
	if (next < argc) {
		if (!strcmp(argv[next], "--help") || !strcmp(argv[next], "-?")) {
			script_usage(NULL);
			return 0;
		}
		if (!strcmp(argv[next], "--version")) {
			script_version();
			return 0; 
		}
	}

	/* Parse the script options */
	for (arg = next; arg < argc && argv[arg][0] == '-'; arg++)
	{
		/* If double-hyphen, then it's a long option */
		if (argv[arg][1] == '-') {
			size_t len = wordlen(argv[arg] + 2, '=');
			for (opt = options; opt && (!opt->longname || strncmp(opt->longname, argv[arg] + 2, len) || opt->longname[len]); opt = opt->next) {
			}

			/* Is it recognized? */
			if (!opt) {
				snprintf(errbuf, sizeof errbuf, "Unrecognized long option %.*s", (int)len + 2, argv[arg]);
				script_usage(errbuf);
				return -1;
			}

			/* Are parameters expected? */
			if (opt->arg) {
				/* Yes.  If the given option name was followed
				 * by "=" then the tail of the argv string is
				 * the value.  Otherwise it's the value of the
				 * next argument.
				 */
				if (argv[arg][len + 2] == '=') {
					if (option_value(context, opt, argv[arg] + 2 + len + 1))
						return -1;
				} else if (arg + 1 < argc) {
					arg++;
					if (option_value(context, opt, argv[arg]))
						return -1;
				} else {
					snprintf(errbuf, sizeof errbuf, "The %.*s option must be followed by an argument", (int)len + 2, argv[arg]);
					script_usage(errbuf);
					return -1;
				}
			} else {
				/* Error if name was followed by "=" and a value */
				if (argv[arg][len + 2] == '=') {
					snprintf(errbuf, sizeof errbuf, "The %.*s option doesn't take a value", (int)len + 2, argv[arg]);
					script_usage(errbuf);
					return -1;
				}

				/* Save it as "true" */
				if (option_value(context, opt, "true"))
					return -1;
			}
		} else { /* single hyphen */
			/* It's a short option, or a series of short options */
			for (letter = 1; argv[arg][letter]; letter++) {
				/* Look for this option */
				for (opt = options; opt && (!opt->shortname || *opt->shortname != argv[arg][letter]); opt = opt->next) {
				}

				/* If not recognized, complain */
				if (!opt) {
					snprintf(errbuf, sizeof errbuf, "The -%c option is not recognized", argv[arg][letter]);
					script_usage(errbuf);
					return -1;
				}

				/* Booleans can be ganged.  Options that take
				 * a value cannot.
				 */
				if (opt->arg) {
					/* It takes a value -- appended or next arg */
					if (argv[arg][letter + 1]) {
						/* value is appended */
						if (option_value(context, opt, argv[arg] + letter + 1))
							return -1;
					} else if (arg + 1 < argc) {
						/* value is in next arg */
						arg++;
						if (option_value(context, opt, argv[arg]))
							return -1;
					}
					break; /* no more option letters in this arg */
				} else {
					/* It is boolean */
					if (option_value(context, opt, "true"))
						return -1;
				}
			}
		}
	}

	/* Maybe parse name=value parameters */
	args = edj_by_key(global, "args");
	assert(args && args->type == EDJ_OBJECT);
	for (; arg < argc; arg++) {
		edj_t *tmp;

		/* Look for the "=" between name and value */
		value = strchr(argv[arg], '=');
		if (!value)
			break;
		value++;

		/* Make a '\0'-terminated copy of name */
		name = malloc(value - argv[arg]);
		strncpy(name, argv[arg], value - argv[arg] - 1);
		name[value - argv[arg] - 1] = '\0';

		/* If value looks like JSON then parse it; else use as string */
		tmp = NULL;
		if (strchr("{[\"-.0123456789", *value) /*}*/
		 || !strcmp("true", value)
		 || !strcmp("false", value)
		 || !strcmp("null", value))
			tmp = edj_parse_string(value);
		if (edj_is_error(tmp)) {
			edj_free(tmp);
			tmp = NULL;
		}
		if (!tmp)
			tmp = edj_string(value, -1);

		/* Add it to "args" */
		edj_append(args, edj_key(name, tmp));

		/* Clean up. Don't free "tmp" because it is part of "args". */
		free(name);
	}

	/* Remember where files (or other) begin in argv. */
	edj_append(global, edj_key("argvNext", edj_from_int(arg - next + 1)));

	/* If files are allowed (or no getopt command declared arguments)
	 * then return arg, so the calling function can add them.  Otherwise
	 * return argc so the calling function knows no files are to be
	 * processed.
	 */
	if (usefiles || (!options && !namevalue))
		return arg;
	return argc;
}

/* Appends a line to existing text.  Existing text may be NULL initially.
 * The added text should not include a newline; that gets added here.
 */
static char *append(char *existing, const char *added)
{
	size_t	len = 0;
	if (existing)
		len = strlen(existing);
	len += strlen(added) + 2; /* for newline and '\0' */
	if (existing)
		existing = realloc(existing, len);
	else
		existing = calloc(len, sizeof(char));
	strcat(existing, added);
	strcat(existing, "\n");
	return existing;
}

/* Make a dynamic copy of a string of a given length */
static char *copylen(const char *str, size_t len)
{
	char	*copy = malloc(len + 1);
	strncpy(copy, str, len);
	copy[len] = '\0';
	return copy;
}


/* This is called to process the arguments of a single getopt command line */
void edjprog_getopt_def(char *argstr)
{
	size_t	len;
	opt_t	*opt;

	/* Classify the arguments */
	if (*argstr == '-') {

		/* Defining an option */

		/* Allocate it */
		opt = malloc(sizeof *opt);
		memset(opt, 0, sizeof *opt);

		/* If there's a short flag, use it */
		if (*++argstr != '-') {
			opt->shortname = copylen(argstr, 1);
			argstr++;
			len = wordlen(argstr, '\0');
			if (len > 0) {
				opt->arg = copylen(argstr, len);
				argstr += len;
			}
			while (*argstr && isspace(*argstr))
				argstr++;
			if (*argstr == '-')
				argstr++;
		}

		/* If there's a long flag, use it */
		if (*argstr == '-') {
			argstr++;
			len = wordlen(argstr, '=');
			opt->longname = copylen(argstr, len);
			argstr += len;
			if (*argstr == '=') {
				argstr++;
				len = wordlen(argstr, '\0');
				if (len > 0 && !opt->arg)
					opt->arg = copylen(argstr, len);
				argstr += len;
			}
			while (*argstr && isspace(*argstr))
				argstr++;
		}

		/* Everything else is the description */
		opt->desc = strdup(argstr);

		/* Append it to the end of the list */
		if (options)
			optend->next = opt;
		else
			options = opt;
		optend = opt;

	} else if (*argstr == '[') {
		/* Defining a version and license */

		/* Parse the version number, if any */
		if (argstr[1] == ']') {
			argstr += 2;
		} else {
			for (len = 0; argstr[len + 1] && argstr[len + 1] != ']'; len++){
			}
			if (version)
				free(version);
			version = malloc(len + 1);
			strncpy(version, argstr + 1, len);
			version[len] = '\0';
			argstr += 1 + len;
			if (*argstr == ']')
				argstr++;
		}
		while (isspace(*argstr))
			argstr++;

		/* Append the license text, if any */
		if (*argstr)
			license = append(license, argstr);
	} else if (!strcmp(argstr, "name=value")) {
		/* This script allows name=value arguments */
		namevalue = 1;
	} else if (!strcmp(argstr, "files")) {
		/* This script allows filenames */
		usefiles = 1;
	} else if (!strcmp(argstr, "usage")) {
		/* Output the usage message */
		script_usage(NULL);
	} else if (!strcmp(argstr, "version")) {
		/* Output the usage message */
		script_version();
	} else {
		/* Anything else is part of the long description */
		desc = append(desc, argstr);
	}
}
