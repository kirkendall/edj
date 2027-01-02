/* style.c
 *
 * This contains functions for outputting text to the user.  Normally this
 * involves writing to stdout/stderr, but it can be intercepted by the user
 * interface.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <unistd.h>
#define _XOPEN_SOURCE
#define __USE_XOPEN
#include <wchar.h>
#include <assert.h>
#include <edj.h>

/* These indicate whether stdout and stderr are connected to a terminal.
 * The alternative is that they're connected to a file/pipe which matters
 * because we don't want to send escape sequences through a file or pipe.
 */
static int stdout_tty;
static int stderr_tty;

/* This is a cache of styles that have been converted from an edj_t row from
 * config.styles to edjstyle_t.  The STYLE_CACHE_HOT influences whether the
 * cache gets re-sorted when an item is found in the cache.
 */
#define STYLE_CACHE 50
#define STYLE_CACHE_HOT 10
static int cache_used = 0;
static edjstyle_t cache[STYLE_CACHE];

/* These store UI-dependent style hooks, set by edj_style_hook */
static int (*uiwrite)(edjstyle_t *style, int isnewstyle, const char *text, size_t len);
static void (*uicreate)(edjstyle_t *style);
static void (*uidestroy)(edjstyle_t *style);

/* Configure UI-specific functions for handling text styles.
 *
 * writestyle() writes text to the screen, and should return 1 if it handles
 * 	output completely, or 0 if the normal output should handle it.
 *
 * initstyle() is called when an edjstyle_t is created.  The UI can use it
 *	to allocate/convert colors, convert colors to numbers its way, or
 *	whatever.  There's also a generic pointer that it can use for any
 *	purpose.
 *
 * termstyle() is called when an edjstyle_t is destroyed.  It can deallocate
 *	colors, and if the generic pointer is used then it can free that
 *	resource.
 */
void edj_style_hook(
	int (*writestyle)(edjstyle_t *style, int isnewstyle, const char *text, size_t len),
	void (initstyle)(edjstyle_t *style),
	void(*termstyle)(edjstyle_t *style))
{
	uiwrite = writestyle;
	uicreate = initstyle;
	uidestroy = termstyle;
}

/* Clobber the cache.  This is called when config.styles is changed */
void edj_style_cache_clear(void)
{
	int	i;

	/* Remove everything from the cache */
	for (i = 0; i < cache_used; i++) {
		if (uidestroy)
			(*uidestroy)(&cache[i]);
		else if (cache[i].uiptr)
			free(cache[i].uiptr);
		free(cache[i].name);
		free(cache[i].fgname);
		free(cache[i].bgname);
	}
	cache_used = 0;
}

/* Convert a standard color name to a number.  "normal" is -1, "black" through
 * "white" are 0-7, and bright/light versions are 8-15, any non-standard color
 * is 16.  Note that an ANSI terminal only supports backgound colors 0-7 but
 * this function doesn't care about that.
 */
static int colornumber(const char *colorname)
{
	static const char *names[] = {
		"normal",
		"black","red","green","brown","blue","magenta","cyan","white",
		"gray","light red","light green","yellow","light blue","light magenta","light cyan","bright white",
		NULL
	};
	int i;

	for (i = 0; names[i] && strcasecmp(colorname, names[i]); i++) {
	}
	return i - 1;
}

/* Look for a boolean attribute in a row.  Return 0 or its bit */
static edjstyleattr_t stylebit(edj_t *row, const char *key, edjstyleattr_t bit) {
	if (edj_is_true(edj_by_key(row, key)))
		return bit;
	return EDJ_STYLE_NONE;
}


/* Search the cache for a given name or description.  If found, return a
 * pointer to its cached values.  If not found, return NULL.
 *
 * IMPORTANT NOTE: Addresses of edjstyle_t may change.  When this function
 * returns a value, any previously returned values become invalid.  If you
 * need to save the value returned by this, you should copy it into a new
 * buffer.
 */
edjstyle_t *edj_style_lookup(const char *name)
{
	int	i;
	int	nounderline;
	edj_t	*row, *tmp, *mustfree = NULL;
	char	*str;

	/* Search for it in the cache */
	for (i = 0; i < cache_used; i++) {
		if (!strcmp(name, cache[i].name)) {
			/* If it is out of the hot zone, then move it into the
			 * hot zone.
			 */
			if (i >= STYLE_CACHE_HOT) {
				edjstyle_t tmp = cache[i];
				memmove(cache, cache + 1, i * sizeof cache[0]);
				cache[0] = tmp;
				i = 0;
			}

			/* Return the found item */
			return &cache[i];
		}
	}

	/* Not found.  Make room for it at cache[0] */
	if (cache_used == STYLE_CACHE) {
		if (uidestroy)
			(*uidestroy)(&cache[cache_used - 1]);
		else if (cache[cache_used - 1].uiptr)
			free(cache[cache_used - 1].uiptr);
		free(cache[cache_used - 1].name);
		free(cache[cache_used - 1].fgname);
		free(cache[cache_used - 1].bgname);
	} else
		cache_used++;
	memmove(&cache[1], &cache[0], (cache_used - 1) * sizeof cache[0]);

	/* Fill in the basics */
	memset(&cache[0], 0, sizeof cache[0]);
	cache[0].name = strdup(name);

	/* If the name starts with "_", that inhibits underlining but doesn't
	 * have any other impact on the lookup.  In particular, the entry in
	 * config.styles will never have a leading "_".
	 */
	nounderline = 0;
	if (*name == '_') {
		name++;
		nounderline = 1;
	}

	/* Look for the name's row in config.styles */
	row = edj_config_style(name, &tmp);

	/* If not found, then start with a copy of "normal" and modify it
	 * by interpreting the name as a config string.
	 */
	if (!row) {
		/* Start with a copy of "normal" */
		row = edj_config_style("normal", NULL);
		mustfree = row = edj_copy(row);

		/* Parse the name like a config string */
		tmp = edj_config_parse(row, name, NULL);

		/* Ignore errors */
		if (tmp)
			edj_free(tmp);
	}

	/* Foreground color */
	str = edj_by_key(row, "fg")->text;
	cache[0].fgname = strdup(str);

	/* Background color (without "on " prefix) */
	str = edj_by_key(row, "bg")->text;
	if (!strncasecmp(str, "on ", 3))
		str += 3;
	cache[0].bgname = strdup(str);

	/* Convert the standard color names into numbers.  The UI
	 * may override these, but even so the UI might find these
	 * to be a handy start.
	 */
	cache[0].uifg = colornumber(cache[0].fgname);
	cache[0].uibg = colornumber(cache[0].bgname);

	/* Other attributes */
	cache[0].attr |= stylebit(row, "bold", EDJ_STYLE_BOLD);
	cache[0].attr |= stylebit(row, "dim", EDJ_STYLE_DIM);
	cache[0].attr |= stylebit(row, "italic", EDJ_STYLE_ITALIC);
	cache[0].attr |= stylebit(row, "underlined", EDJ_STYLE_UNDERLINED);
	cache[0].attr |= stylebit(row, "doublelined", EDJ_STYLE_DOUBLELINED);
	cache[0].attr |= stylebit(row, "overlined", EDJ_STYLE_OVERLINED);
	cache[0].attr |= stylebit(row, "blinking", EDJ_STYLE_BLINKING);
	cache[0].attr |= stylebit(row, "boxed", EDJ_STYLE_BOXED);
	cache[0].attr |= stylebit(row, "strike", EDJ_STYLE_STRIKE);
	cache[0].attr |= stylebit(row, "stderr", EDJ_STYLE_STDERR);

	/* If underlining is inhibited via "_" then enforce that */
	if (nounderline)
		cache[0].attr &= ~(EDJ_STYLE_UNDERLINED|EDJ_STYLE_DOUBLELINED);

	/* If a UI hook has been set, invoke it */
	if (uicreate)
		(*uicreate)(&cache[0]);

	/* Clean up and return */
	if (mustfree)
		edj_free(mustfree);
	return &cache[0];
}



/* This points to the member value in edj_config for the current set of
 * colors and other attributes.  If none are selected, this will be NULL.
 */
static const char *curstyle;	/* Name of the current style */
static edjstyle_t *jstyle;	/* Interpretation of the current style */
static FILE *outfp;		/* stdout or stderr, depending on style */
static int didesc;		/* boolean: Are attributes currently set? */

/* This stores a pointer to a function to handle the result of a stand-alone
 * expression.  Some user interfaces will use this to display the result in a
 * data-viewer window.
 */
static int (*result_hook)(edj_t *result);


/* Convert a edjstyle_t into an ANSI escape sequence. */
static void esc(char *buf, edjstyle_t *style)
{
	char	*wholebuf = buf;

	/* Start the escape sequence */
	*buf++ = '\033';
	*buf++ = '[';

	/* Foreground and background */
	if (style->uifg >= 0 && style->uifg <= 7) {
		*buf++ = '3';
		*buf++ = style->uifg + '0';
		*buf++ = ';';

	} else if (style->uifg >= 8 && style->uifg <= 15) {
		*buf++ = '9';
		*buf++ = style->uifg - 8 + '0';
		*buf++ = ';';
	}
	if (style->uibg >= 0 && style->uibg <= 7) {
		*buf++ = '4';
		*buf++ = style->uibg + '0';
		*buf++ = ';';
	}

	/* Other attributes */
	if (style->attr & EDJ_STYLE_BOLD) {
		*buf++ = '1';
		*buf++ = ';';
	}
	if (style->attr & EDJ_STYLE_DIM) {
		*buf++ = '2';
		*buf++ = ';';
	}
	if (style->attr & EDJ_STYLE_ITALIC) {
		*buf++ = '3';
		*buf++ = ';';
	}
	if (style->attr & EDJ_STYLE_UNDERLINED) {
		*buf++ = '4';
		*buf++ = ';';
	}
	if (style->attr & EDJ_STYLE_DOUBLELINED) {
		*buf++ = '2';
		*buf++ = '1';
		*buf++ = ';';
	}
	if (style->attr & EDJ_STYLE_OVERLINED) {
		*buf++ = '5';
		*buf++ = '3';
		*buf++ = ';';
	}
	if (style->attr & EDJ_STYLE_BLINKING) {
		*buf++ = '5';
		*buf++ = ';';
	}
	if (style->attr & EDJ_STYLE_BOXED) {
		*buf++ = '7';
		*buf++ = ';';
	}
	if (style->attr & EDJ_STYLE_STRIKE) {
		*buf++ = '9';
		*buf++ = ';';
	}

	/* We should have an extra ";" at the end, which we'll convert to
	 * 'm' to complete the sequence.  If there is no ';' then there are
	 * no attributes set so we might as well skip the whole sequence.
	 */
	if (buf[-1] == ';') {
		buf[-1] = 'm';
		buf[0] = '\0';
	} else
		*wholebuf = '\0';
}

/* Write text in a given style. */
void edj_style_write(edjformat_t *format, const char *style, const char *text, size_t len)
{
	int	isnewstyle;
	char	escbuf[32];

	/* If writing to a file/pipe, then just do it */
	if (format && format->fp && !isatty(fileno(format->fp))) {
		fwrite(text, 1, len, format->fp);
		return;
	}

	/* If given a style name, and it's different from what we have now,
	 * then look it up.
	 */
	isnewstyle = 0;
	if (!style)
		style = curstyle ? curstyle : "normal";
	if (!curstyle || strcmp(style, curstyle)) {
		/* If we're using escape sequences to change styles, and we
		 * did indeed send one, then turn off that style now.
		 */
		if (didesc) {
			fwrite("\033[m", 1, 3, outfp);
			didesc = 0;
		}

		/* Look up the new style. */
		isnewstyle = 1;
		curstyle = style;
		jstyle = edj_style_lookup(style);

		/* If the user interface supports writing to stdout/stderr,
		 * then choose which one to write to, based on style.stderr.
		 */
		outfp = (jstyle->attr & EDJ_STYLE_STDERR) ? stderr : stdout;
	}

	/* If there's a hook, give it a shot */
	if (uiwrite && (*uiwrite)(jstyle, isnewstyle, text, len))
		return;

	/* Nope, we need to do this the old-school way */

	/* If connected to a tty, then maybe output an escape sequence to
	 * set attributes.
	 */
	if ((!format || format->color) && (outfp == stdout ? stdout_tty : stderr_tty)) {
		/* Generate the escape sequence */
		esc(escbuf, jstyle);

		/* Send it, unless empty */
		if (*escbuf) {
			fputs(escbuf, outfp);
			didesc = 1;
		} else if (didesc) {
			fputs("\033[m", outfp);
			didesc = 0;
		}
	}

	/* Send the text */
	if (len > 0)
		fwrite(text, 1, len, outfp);
}

/* Write text to the user. "format" is the general format info, including the
 * format->fp field for writing to files.  "style" is the name of a member of
 * edj_config * that defines the colors and other attributes of the text; you
 * can prefix it with "_" to inhibit underlining. "fmt" is a printf-style
 * formatting string.
 */
void edj_style_printf(edjformat_t *format, const char *style, const char *fmt, ...)
{
	static char *buf;
	static size_t buflen;
	size_t len;
	va_list ap;

	/* If no format specified, use default */
	if (!format)
		format = &edj_format_default;

	/* If writing to a file/pipe, then just do it */
	if (format->fp && !isatty(fileno(format->fp))) {
		outfp = format->fp;
		va_start(ap, fmt);
		vfprintf(format->fp, fmt, ap);
		va_end(ap);
		return;
	}

	/* Initial buffer size guess is fairly modest */
	if (!buf) {
		buflen = 1024;
		buf = malloc(buflen);

		/* While we're at it, let's figure out whether stdout and
		 * stderr refer to ttys or files/pipes.
		 */
		stdout_tty = isatty(fileno(stdout));
		stderr_tty = isatty(fileno(stderr));
	}

	/* Try to print the text into the buffer. */
	if (!fmt || *fmt == '\0')
		len = 0;
	else {
		va_start(ap, fmt);
		len = vsnprintf(buf, buflen, fmt, ap);
		va_end(ap);

		/* If it didn't fit, expand the buffer and try again */
		if (len >= buflen) {
			buflen = (len | 0x3ff) + 1;
			buf = realloc(buf, buflen);

			va_start(ap, fmt);
			len = vsnprintf(buf, buflen, fmt, ap);
			va_end(ap);
		}
	}

	/* Write it to the user's display */
	edj_style_write(format, style, buf, len);
}

/* Write a single character to the user.  If you pass a byte from a multibyte
 * UTF-8 character, this will accumulate all bytes before sending it to the
 * user's terminal or the user interface.  This will use the same attributes
 * as the most recent edj_style_printf() call.
 */
void edj_style_ch(int ch)
{
	static char buf[10];
	static int used;

	/* If writing to a file, just do it */
	if (!outfp)
		outfp = stdout;
	if (outfp != stdout && outfp != stderr) {
		fputc(ch, outfp);
		return;
	}

	/* Add it to the buffer. */
	buf[used++] = (char)ch;

	/* If multibyte and we need more bytes, then that's all we'll do for now */
	if ((buf[0] & 0xe0) == 0xc0 && used < 2)
		return;
	if ((buf[0] & 0xf0) == 0xe0 && used < 3)
		return;
	if ((buf[0] & 0xf8) == 0xf0 && used < 4)
		return;

	/* Give the hook a chance, if there is one.  Else just write it */
	if (!uiwrite || (*uiwrite)(jstyle, 0, buf, used))
		fwrite(buf, 1, used, outfp);
	used = 0;
}

/* This is called for anything that's output as the result of an expression
 * on a line by itself (not part of an assignment or other command).  The
 * function returns 0 if the result can be freed, or 1 if the user interface
 * is going to hold on to it for a while and then free it.  The default
 * behavior is to do nothing and return 0, but fancier user interfaces may
 * display the result in a data viewer window.
 */
int edj_style_result(edj_t *result)
{
	/* If there's a hook, give it a shot */
	if (result_hook && (*result_hook)(result))
		return 1;

	/* Do nothing and return 0, so the result is freed */
	return 0;
}

/* Register a function to handle the result of stand-alone expressions.  The
 * edj_style_result() function calls this to give the user interface a chance
 * to save the result in a data viewer window or something.  The handler
 * function should return 0 if the result will not be used and should be freed,
 * or 1 if the user interface is using it and wants to be responsible for
 * freeing it later.
 */
void edj_style_result_hook(int (*handler)(edj_t *result))
{
	result_hook = handler;
}
