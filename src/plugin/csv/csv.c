#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <edj.h>

static char *csvsettings = "{"
	"\"backslash\":true,"	/* Use \x sequences when generating CSV */
	"\"crlf\":false,"	/* Output \r\n as newlines, instead of \n */
	"\"headless\":false,"	/* First row is data, not column headings */
	"\"emptynull\":false,"	/* Parse empty/missing cells as null, not "" */
	"\"pad\":false"		/* Pad short rows to full width of headings */
"}";

/*****************************************************************************/
/* CSV output                                                                */
/*****************************************************************************/

static int backslash;
static int crlf;
static int headless;

/* Output a single number, string, or symbol in CSV notation */
static void csvsingle(edj_t *elem, edjformat_t *format)
{
	char	*s;

	/* Defend against NULL */
	if (!elem)
		return;

	/* Output values in a type-dependent way */
	switch (elem->type) {
	case EDJ_NUMBER:
		/* could be binary int or double, or it could be text */
		if (elem->text[0] == '\0' && elem->text[1] == 'i')
			fprintf(format->fp, "%d", EDJ_INT(elem));
		else if (elem->text[0] == '\0' && elem->text[1] == 'd')
			fprintf(format->fp, "%.*g", format->digits, EDJ_DOUBLE(elem));
		else
			fputs(elem->text, format->fp);
		break;
	case EDJ_BOOLEAN:
		fputs(elem->text, format->fp);
		break;
	case EDJ_NULL:
		fputs(format->null, format->fp);
		break;
	case EDJ_STRING:
		putc('"', format->fp);
		for (s = elem->text; *s; s++) {
			if (*s == '\n') {
				if (crlf)
					putc('\r', format->fp);
				putc('\n', format->fp);
			} else if ((unsigned char)*s < ' ' || *s == '\177') {
				/* omit control characters */
			} else if (backslash && (*s == '"' || *s == '\\')) {
				putc('\\', format->fp);
				putc(*s, format->fp);
			} else if (*s == '"') {
				putc('"', format->fp);
				putc('"', format->fp);
			} else if ((*s & 0x80) != 0 && format->ascii) {
				char buf[13], *c;
				s = (char *)edj_mbs_ascii(s, buf);
				s--; /* because for-loop does s++ */
				for (c = buf; *c; c++) {
					if (*c == '\\')
						putc('\\', format->fp);
					putc(*c, format->fp);
				}
			} else {
				putc(*s, format->fp);
			}
		}
		putc('"', format->fp);
		break;
	default:
		;/* Omit arrays/objects that are part of a "mixed" column */
	}
}

/* Output a CSV table */
static void csvprint(edj_t *json, edjformat_t *format)
{
	edj_t	*headers;
	edj_t	*row, *col;
	char	*t;
	int	first;

	/* Check options */
	backslash = edj_is_true(edj_config_get("plugin.csv", "backslash"));
	crlf = edj_is_true(edj_config_get("plugin.csv", "crlf"));
	headless = edj_is_true(edj_config_get("plugin.csv", "headless"));

	/* Collect column names */
	headers = edj_explain(NULL, json->first, 0);
	if (!format->quick) {
		for (row = json->first->next; row; row = row->next)
			headers = edj_explain(headers, row, 0);
	}

	/* Output column names, unless headless */
	if (!headless) {
		for (col = headers->first, first = 1; col; col = col->next) {
			/* Skip arrays and objects */
			t = edj_text_by_key(col, "type");
			if (!strcmp("table", t) || !strcmp("array", t) || !strncmp("object", t, 6))
				continue;

			/* Comma before all but first */
			if (!first)
				putc(',', format->fp);
			first = 0;

			/* Output the key */
			csvsingle(edj_by_key(col, "key"), format);
		}
		putc('\n', format->fp);
	}

	/* For each row... */
	for (row = json->first; row && !edj_interrupt; row = row->next) {
		/* Output each column.  Do it in header order, for consistency*/
		for (col = headers->first, first = 1; col; col = col->next) {
			/* Skip arrays and objects */
			t = edj_text_by_key(col, "type");
			if (!strcmp("table", t) || !strcmp("array", t) || !strncmp("object", t, 6))
				continue;

			/* Comma before all but first */
			if (!first)
				putc(',', format->fp);
			first = 0;

			/* Output the data */
			csvsingle(edj_by_key(row, edj_text_by_key(col, "key")), format);
		}
		putc('\n', format->fp);
	}

	/* Free the column data */
	edj_free(headers);
}

/* Write CSV data out to a file */
static int csvupdate(edj_t *data, const char *filename)
{
	FILE *fp;
	edjformat_t format;

	/* Fail if not a table */
	if (!edj_is_table(data))
		return 0;

	/* Open the file */
	fp = edj_file_update(filename);

	/* Write the CSV data to the file */
	format = edj_format_default;
	format.fp = fp;
	csvprint(data, &format);

	/* Close it */
	fclose(fp);
	return 1;
}

/* Aggregate function for writing to a file */
typedef struct {
	char **column;	/* Array of column headers -- must be first */
	FILE *fp;	/* File pointer to write to -- must be second */
	int ncolumns;	/* number of columns in column[] */
	int nrows;	/* number of rows */
	const char *error; /* Error message (NULL if none) */
} agcsv_t;
static edj_t *jfn_writeCSV(edj_t *args, void *agdata)
{
	agcsv_t *ag = (agcsv_t *)agdata;
	if (ag->error)
		return edj_error_null(NULL, "%s", ag->error);
	return edj_null(); /* ... or edj_from_int(ag->nrows); */
	/* NOTE: edj will automatically free ag->columns and close ag->fp */
}
static void   jag_writeCSV(edj_t *args, void *agdata)
{
	agcsv_t *ag = (agcsv_t *)agdata;
	size_t	totallen;
	int	col;
	edj_t	*member;
	char	*str;
	edjformat_t format;

	/* If we already tried & failed to open a file, then do nothing */
	if (ag->fp == EDJ_NOFILE)
		return;

	/* Not entirely empty */
	ag->nrows++;

	/* We expect two arguments: The a data row (an object) and the
	 * name of the file to write to.
	 */
	if (args->first->type != EDJ_OBJECT
	 || !args->first->next
	 || args->first->next->type != EDJ_STRING) {
		ag->error = "writeCSVArgs:writeCSV() requires a data object and a filename as arguments";
		return;
	}

	/* First time, allocate column headers and output them */
	if (!ag->column) {
		/* Fetch options */
		backslash = edj_is_true(edj_config_get("plugin.csv", "backslash"));
		crlf = edj_is_true(edj_config_get("plugin.csv", "crlf"));
		headless = 0;

		/* Open the file */
		if (!strcmp(args->first->next->text, "-"))
			ag->fp = stdout;
		else {
			ag->fp = fopen(args->first->next->text, "w");
			if (!ag->fp) {
				ag->error = "writeCSVOpen:writeCSV() could not open file";
				ag->fp = EDJ_NOFILE;
				return;
			}
		}

		/* Count the memory needed to store the keys */
		for (totallen = 0, col = 0, member = args->first->first;
		     member;
		     member = member->next) {
			if (member->first->type != EDJ_STRING
			 && member->first->type != EDJ_NUMBER
			 && member->first->type != EDJ_BOOLEAN)
				continue;
			totallen += strlen(member->text) + 1;
			col++;
		}
		ag->ncolumns = col;

		/* Allocate memory for the columns */
		ag->column = malloc(ag->ncolumns * sizeof(char *) + totallen);

		/* Store the column names */
		for (col = 0, member = args->first->first, str = (char *)&ag->column[ag->ncolumns];
		     member;
		     member = member->next, str += strlen(str) + 1) {
			if (member->first->type != EDJ_STRING
			 && member->first->type != EDJ_NUMBER
			 && member->first->type != EDJ_BOOLEAN)
				continue;
			strcpy(str, member->text);
			ag->column[col++] = str;
		}

		/* Output the column headers.  We can't use csvsingle() for
		 * this because the ag->columns just stores text, not edj_t's
		 */
		for (col = 0; col < ag->ncolumns; col++) {
			putc('"', ag->fp);
			fputs(ag->column[col], ag->fp);
			putc('"', ag->fp);
			if (col + 1 < ag->ncolumns)
				putc(',', ag->fp);
		}
		if (crlf)
			putc('\r', ag->fp);
		putc('\n', ag->fp);
	}

	/* Output this row's data.  Note that we MUST output them in the same
	 * order every time, so we loop over the column names in ag->column[]
	 */
	format = edj_format_default;
	format.fp = ag->fp;
	for (col = 0; col < ag->ncolumns; col++) {
		csvsingle(edj_by_key(args->first, ag->column[col]), &format);
		if (col + 1 < ag->ncolumns)
			putc(',', ag->fp);
	}
		if (crlf)
			putc('\r', ag->fp);
	putc('\n', ag->fp);
}

/*****************************************************************************/
/* CSV Parser                                                                */

static int emptynull;
static int pad;

/* Parse a single CSV cell and return it as JSON.  If refend isn't NULL, then
 * store the pointer to the comma or newline after the cell there.  If the
 * cell text appears to be malformed, return NULL.
 */
static edj_t *csvcell(const char *buf, size_t len, const char **refcursor)
{
	const char *cursor = *refcursor;
	size_t clen, i, j;
	int	digits;
	edj_t	*cell;

	/* Skip whitespace */
	while (cursor < &buf[len] && *cursor == ' ')
		cursor++;

	/* If invalid character (including CR not part of CRLF), return NULL. */
	if (*cursor == '\r'&& cursor[1] == '\n')
		cursor++;
	*refcursor = cursor;
	if (*cursor < ' ' && *cursor != '\n') {
		return NULL;
	}

	/* If nothing, return null or "" */
	if (*cursor == ',' || *cursor == '\n') {
		if (emptynull)
			return edj_null();
		else
			return edj_string("", 0);
	}

	/* Is it quoted? */
	if (*cursor == '"') {
		/* Find the closing quote */
		for (clen = 1; &cursor[clen] != &buf[len]; clen++) {
			if (cursor[clen] == '"' && cursor[clen + 1] != '"')
				break;
			else if (cursor[clen] == '"') /* && [clen + 1] == '"' */
				clen++;
			else if (cursor[clen] == '\\')
				clen++;
			else if (cursor[clen] == '\0')
				return NULL;
		}

		/* If no closing quote, it's malformed */
		if (&cursor[clen] == &buf[len])
			return NULL;

		/* Allocate a string to hold it.  The clen is actually at least
		 * one character too high (for quotes).  Backslash escapes and
		 * double-quotes may also included in clen, but the excess is
		 * not enough to worry about.
		 */
		cell = edj_string("", clen - 1);

		/* Copy the text into the string */
		for (i = 1, j = 0; i < clen; ) {
			if (cursor[i] == '"' && cursor[i + 1] == '"') {
				cell->text[j++] = '"';
				i += 2;
			} else if (cursor[i] == '\\') {
				switch (cursor[i + 1]) {
				case 'b': cell->text[j++] = '\b'; break;
				case 'f': cell->text[j++] = '\f'; break;
				case 'n': cell->text[j++] = '\n'; break;
				case 'r': cell->text[j++] = '\r'; break;
				case 't': cell->text[j++] = '\t'; break;
				default:
					if (isalpha(cursor[i + 1])) {
						edj_free(cell);
						return NULL;
					}
					cell->text[j++] = cursor[i + 1];
				}
				i += 2;
			} else {
				cell->text[j++] = cursor[i++];
			}
		}
		cell->text[j] = '\0';

		/* Skip past any trailing whitespace */
		cursor += clen + 1;
		while (cursor < &buf[len] && *cursor == ' ')
			cursor++;
	} else {
		/* Count its length */
		for (clen = 1; &cursor[clen] != &buf[len]; clen++) {
			if (cursor[clen] == ',' || (cursor[clen] & 0xff) < ' ')
				break;
		}

		/* Trim trailing whitespace */
		for (i = clen; i > 0 && cursor[i - 1] == ' '; i--) {
		}

		/* Does it look like a number? */
		j = 0;
		digits = 0;
		if (cursor[j] == '-')
			j++;
		for (; j < i && isdigit(cursor[j]); j++)
			digits++;
		if (cursor[j] == '.') {
			j++;
			for (; j < i && isdigit(cursor[j]); j++)
				digits++;
		}
		if (digits && j == i) {
			/* Yes, it's a number */
			cell = edj_number(cursor, i);
		} else {
			/* It's a string */
			cell = edj_string(cursor, i);
		}

		/* Move past the cell and any trailing whitespace */
		cursor += clen;
	}

	/* We expect to end on a comma or newline.  If we got a CR then it
	 * might be part of a CRLF.
	 */
	if (cursor < &buf[len] && *cursor == '\r')
		cursor++;

	/* Return the cell */
	*refcursor = cursor;
	return cell;
}

/* Parse a CSV row and return it as either a JSON array (if columns is NULL) or
 * a JSON object (if columns is an array of column names).  If refend isn't
 * NULL then store a pointer to the final newline there.  If the row is
 * malformed then return a JSON error null.  If no more data is available,
 * it returns NULL.
 *
 * The idea is that you'll call this first with NULL for columns to read the
 * column heading row as an array, and then pass that array as columns for the
 * remainder of the rows.
 */
static edj_t *csvrow(const char *buf, size_t len, const char **refcursor, edj_t *columns)
{
	edj_t	*row, *col, *cell;

	/* If end of data, then return NULL.  This can mean hitting the end of
	 * buf, or encountering an empty line.
	 */
	while (*refcursor < &buf[len] && **refcursor == ' ')
		(*refcursor)++;
	while (*refcursor < &buf[len] && **refcursor == '\r' && (*refcursor)[1] == '\n')
		(*refcursor)++;
	if (*refcursor == &buf[len] || !**refcursor || **refcursor == '\n')
		return NULL;

	/* Allocate the row */
	if (columns) {
		row = edj_object();
		col = columns->first;
	} else {
		row = edj_array();
		col = NULL;
	}

	/* For each cell of the row... */
	while (*refcursor < &buf[len] && **refcursor != '\n') {
		/* Fetch the cell contents */
		cell = csvcell(buf, len, refcursor);

		/* If malformed, then and return an error */
		if (!cell) {
			edj_free(row);
			if (col)
				return edj_error_null(NULL, "Malformed %s data for \"%s\" column", "csv", col->text);
			return edj_error_null(NULL, "Malformed %s data in header", "csv");
		}

		/* If more data cells than column headings, return an error */
		if (columns && !col) {
			edj_free(row);
			return edj_error_null(NULL, "Too many %s data columns", "csv");
		}

		/* Append it to the row */
		if (columns) {
			edj_append(row, edj_key(col->text, cell));
			col = col->next;
		} else
			edj_append(row, cell);

		/* csvcell() leaves the cursor on the ending comma.  Move past
		 * that for the next cell.
		 */
		if (*refcursor < &buf[len] && **refcursor == ',')
			(*refcursor)++;
	}

	/* If this row is short, and we're supposed to pad short rows, do it */
	while (pad && col) {
		if (emptynull)
			cell = edj_null();
		else
			cell = edj_string("", 0);
		edj_append(row, edj_key(col->text, cell));
		col = col->next;
	}

	/* Move past the newline. */
	if (*refcursor < &buf[len] && **refcursor == '\n')
		(*refcursor)++;

	/* Return the row */
	return row;
}

/* Return 1 if "str" appears to be CSV, else return 0 */
static int csvtest(const char *str, size_t len)
{
	edj_t *columns, *data;
	const char *cursor;
	int commas = 0;

	/* Doing this efficiently is slightly trickier than it may seem.
	 * Since JSON or XML data will often be one big line, trying to parse
	 * the first line as one big CSV header can waste a lot of time.
	 * To avoid this, we do a few simpler tests first.
	 */
	if (strchr("{[<", *str))
		return 0; /* starts with a character typical of JSON or XML */
	for (cursor = str, commas = 0; cursor < &str[len]; cursor++) {
		if (cursor >= &str[16384])
			return 0; /* extremely long line, not typical of CSV */
		if (!*str)
			return 0; /* NUL byte, probably binary */
		if (*cursor == ',')
			commas++;
		if (*cursor == '\n')
			break;
	}
	if (commas == 0)
		return 0; /* No commas in first line */
	if (commas > 500)
		return 0; /* Crazy high number of commas */

	/* Read the column headings */
	cursor = str;
	columns = csvrow(str, len, &cursor, NULL);

	/* If malformed or no info, then it isn't CSV */
	if (!columns || columns->type == EDJ_NULL || edj_length(columns) < 2) {
		edj_free(columns);
		return 0;
	}

	/* Read the first data row */
	data = csvrow(str, len, &cursor, NULL);

	/* If malformed, no info, or too many data cells, then it isn't CSV */
	if (!data || data->type == EDJ_NULL || edj_length(columns) < edj_length(data)) {
		edj_free(columns);
		edj_free(data);
		return 0;
	}

	/* It looks like CSV to me.  Clean up and return 1 */
	edj_free(columns);
	edj_free(data);
	return 1;
}

/* Parse "buf" and return its contents as a JSON table.  Store a pointer to
 * the end of the parsed text at "refend" unless "refend" is NULL.  If an error
 * is detected, store a pointer to the location of the error at "referr" (if
 * "referr" is not NULL) and return an edj_t containing an error null.
 */
static edj_t *csvparse(const char *buf, size_t len, const char **refend, const char **referr)
{
	edj_t *columns = NULL, *row, *table;
	const char *cursor;

	/* Check options */
	headless = edj_is_true(edj_config_get("plugin.csv", "headless"));
	emptynull = edj_is_true(edj_config_get("plugin.csv", "emptynull"));
	pad = edj_is_true(edj_config_get("plugin.csv", "pad"));

	/* If headless, then just parse each row as an array, and append the
	 * row's array as an element to the document's array.  The result
	 * isn't a "table" as edj defines it, but it's the best we can do.
	 */
	if (headless) {
		table = edj_array();
		cursor = buf;
		while (cursor < &buf[len] && *cursor != '\n') {
			row = csvrow(buf, len, &cursor, columns);
			if (!row)
				break;
			edj_append(table, row);
		}
		return table;
	}

	/* Parse the heading row */
	cursor = buf;
	columns = csvrow(buf, len, &cursor, NULL);
	if (!columns || columns->type == EDJ_NULL || edj_length(columns) < 2) {
		/* Store the cursor position */
		if (*refend)
			*refend = cursor;
		if (*referr)
			*referr = cursor;

		/* If we got an error, return the error */
		if (columns && columns->type == EDJ_NULL && !*columns->text)
			return columns; /* an error */

		/* Otherwise, generate an error and return it */
		edj_free(columns);
		return edj_error_null(NULL, "Unable to parse \"%s\" data", "csv");
	}

	/* Parse each data row, and collect as an array of objects */
	table = edj_array();
	while (cursor < &buf[len] && *cursor != '\n') {
		row = csvrow(buf, len, &cursor, columns);
		if (!row)
			break;
		if (row->type == EDJ_NULL && *row->text) {
			edj_free(table);
			return row;
		}
		edj_append(table, row);
	}

	/* Clean up and return the data */
	edj_free(columns);
	if (refend)
		*refend = cursor;
	return table;
}

/*****************************************************************************/

/* This is the init function.  It registers all of the above functions, and
 * adds some constants to the Math object.
 */
char *plugincsv()
{
	edj_t	*section, *settings;

	/* Add options for CSV */
	section = edj_by_key(edj_config, "plugin");
	settings = edj_parse_string(csvsettings);
	edj_append(section, edj_key("csv", settings));

	/* Register the functions, table format, and parser */
	edj_calc_aggregate_hook("csv", "writeCSV", "Aggregate function for writing to a CSV file", "row:object, filename:string", "null", jfn_writeCSV, jag_writeCSV, sizeof(agcsv_t), EDJFUNC_FCLOSE|EDJFUNC_FREE);
	edj_print_table_hook("csv", csvprint);
	edj_parse_hook("csv", "csv", ".csv", "text/csv", csvtest, csvparse, csvupdate);

	/* Success */
	return NULL;
}
