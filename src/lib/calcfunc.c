#include <sys/types.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <regex.h>
#include <ctype.h>
#include <assert.h>
#include <time.h>
#include <locale.h>
#include <monetary.h>
#define _XOPEN_SOURCE
#define __USE_XOPEN
#include <wchar.h>
#include <edj.h>

/* This file mostly implements the built-in functions.  It also defines
 * the edj_calc_function() function for adding user-defined functions.
 *
 * The edj_calc_parse() function converts argument lists into array generators
 * so the built-in functions are always passed a EDJ_ARRAY of the arguments.
 * For function calls of the form expr.func(args), expr is moved to become
 * the first argument, so it looks like func(expr, args).
 *
 * The edj_calc() function handles automatically frees the argument list.
 * Your function should allocate new a new edj_t tree and return that;
 * it should not attempt to reuse parts of the argument list.  As a special
 * case, if your function is going to return "null" then you can have it
 * return C's NULL pointer instead of an edj_t.
 *
 * Aggregate functions are divided into two parts: an aggregator function
 * and a final function.  Memory for storing aggregated results (e.g.,
 * counts and totals) is automatically allocated/freed, and is passed
 * to the functions as "agdata".
 */

/* Several aggregate functions use these to store results */
typedef struct { int count; double val; } agdata_t;
typedef struct { edj_t *json; char *sval; int count; double dval; } agmaxdata_t;
typedef struct { char *ag; size_t size;} agjoindata_t;

/* Forward declarations of the built-in non-aggregate functions */
static edj_t *jfn_toUpperCase(edj_t *args, void *agdata);
static edj_t *jfn_toLowerCase(edj_t *args, void *agdata);
static edj_t *jfn_toMixedCase(edj_t *args, void *agdata);
static edj_t *jfn_simpleKey(edj_t *args, void *agdata);
static edj_t *jfn_substr(edj_t *args, void *agdata);
static edj_t *jfn_hex(edj_t *args, void *agdata);
static edj_t *jfn_toString(edj_t *args, void *agdata);
static edj_t *jfn_isString(edj_t *args, void *agdata);
static edj_t *jfn_isArray(edj_t *args, void *agdata);
static edj_t *jfn_isTable(edj_t *args, void *agdata);
static edj_t *jfn_isObject(edj_t *args, void *agdata);
static edj_t *jfn_isNumber(edj_t *args, void *agdata);
static edj_t *jfn_isInteger(edj_t *args, void *agdata);
static edj_t *jfn_isNaN(edj_t *args, void *agdata);
static edj_t *jfn_isDate(edj_t *args, void *agdata);
static edj_t *jfn_isTime(edj_t *args, void *agdata);
static edj_t *jfn_isDateTime(edj_t *args, void *agdata);
static edj_t *jfn_isPeriod(edj_t *args, void *agdata);
static edj_t *jfn_typeOf(edj_t *args, void *agdata);
static edj_t *jfn_deferTypeOf(edj_t *args, void *agdata);
static edj_t *jfn_blob(edj_t *args, void *agdata);
static edj_t *jfn_sizeOf(edj_t *args, void *agdata);
static edj_t *jfn_widthOf(edj_t *args, void *agdata);
static edj_t *jfn_heightOf(edj_t *args, void *agdata);
static edj_t *jfn_levenshtein(edj_t *args, void *agdata);
static edj_t *jfn_keys(edj_t *args, void *agdata);
static edj_t *jfn_trim(edj_t *args, void *agdata);
static edj_t *jfn_trimStart(edj_t *args, void *agdata);
static edj_t *jfn_trimEnd(edj_t *args, void *agdata);
static edj_t *jfn_padStart(edj_t *args, void *agdata);
static edj_t *jfn_padEnd(edj_t *args, void *agdata);
static edj_t *jfn_concat(edj_t *args, void *agdata);
static edj_t *jfn_orderBy(edj_t *args, void *agdata);
static edj_t *jfn_groupBy(edj_t *args, void *agdata);
static edj_t *jfn_flat(edj_t *args, void *agdata);
static edj_t *jfn_slice(edj_t *args, void *agdata);
static edj_t *jfn_repeat(edj_t *args, void *agdata);
static edj_t *jfn_toFixed(edj_t *args, void *agdata);
static edj_t *jfn_distinct(edj_t *args, void *agdata);
static edj_t *jfn_unroll(edj_t *args, void *agdata);
static edj_t *jfn_nameBits(edj_t *args, void *agdata);
static edj_t *jfn_keysValues(edj_t *args, void *agdata);
static edj_t *jfn_charAt(edj_t *args, void *agdata);
static edj_t *jfn_charCodeAt(edj_t *args, void *agdata);
static edj_t *jfn_fromCharCode(edj_t *args, void *agdata);
static edj_t *jfn_replace(edj_t *args, void *agdata);
static edj_t *jfn_replaceAll(edj_t *args, void *agdata);
static edj_t *jfn_match(edj_t *args, void *agdata);
static edj_t *jfn_matchAll(edj_t *args, void *agdata);
static edj_t *jfn_includes(edj_t *args, void *agdata);
static edj_t *jfn_indexOf(edj_t *args, void *agdata);
static edj_t *jfn_lastIndexOf(edj_t *args, void *agdata);
static edj_t *jfn_startsWith(edj_t *args, void *agdata);
static edj_t *jfn_endsWith(edj_t *args, void *agdata);
static edj_t *jfn_split(edj_t *args, void *agdata);
static edj_t *jfn_getenv(edj_t *args, void *agdata);
static edj_t *jfn_stringify(edj_t *args, void *agdata);
static edj_t *jfn_parse(edj_t *args, void *agdata);
static edj_t *jfn_parseInt(edj_t *args, void *agdata);
static edj_t *jfn_parseFloat(edj_t *args, void *agdata);
static edj_t *jfn_find(edj_t *args, void *agdata);
static edj_t *jfn_grep(edj_t *args, void *agdata);
static edj_t *jfn_hash(edj_t *args, void *agdata);
static edj_t *jfn_diff(edj_t *args, void *agdata);
static edj_t *jfn_common(edj_t *args, void *agdata);
static edj_t *jfn_date(edj_t *args, void *agdata);
static edj_t *jfn_time(edj_t *args, void *agdata);
static edj_t *jfn_dateTime(edj_t *args, void *agdata);
static edj_t *jfn_period(edj_t *args, void *agdata);
static edj_t *jfn_money(edj_t *args, void *agdata);
static edj_t *jfn_abs(edj_t *args, void *agdata);
static edj_t *jfn_random(edj_t *args, void *agdata);
static edj_t *jfn_sign(edj_t *args, void *agdata);
static edj_t *jfn_wrap(edj_t *args, void *agdata);
static edj_t *jfn_gap(edj_t *args, void *agdata);
static edj_t *jfn_sleep(edj_t *args, void *agdata);
static edj_t *jfn_writeJSON(edj_t *args, void *agdata);
static edj_t *jfn_netrc(edj_t *args, void *agdata);
static edj_t *jfn_dotKey(edj_t *args, void *agdata);

/* Forward declarations of the built-in aggregate functions */
static edj_t *jfn_count(edj_t *args, void *agdata);
static void   jag_count(edj_t *args, void *agdata);
static edj_t *jfn_rowNumber(edj_t *args, void *agdata);
static void   jag_rowNumber(edj_t *args, void *agdata);
static edj_t *jfn_min(edj_t *args, void *agdata);
static void   jag_min(edj_t *args, void *agdata);
static edj_t *jfn_max(edj_t *args, void *agdata);
static void   jag_max(edj_t *args, void *agdata);
static edj_t *jfn_avg(edj_t *args, void *agdata);
static void   jag_avg(edj_t *args, void *agdata);
static edj_t *jfn_sum(edj_t *args, void *agdata);
static void   jag_sum(edj_t *args, void *agdata);
static edj_t *jfn_product(edj_t *args, void *agdata);
static void   jag_product(edj_t *args, void *agdata);
static edj_t *jfn_any(edj_t *args, void *agdata);
static void   jag_any(edj_t *args, void *agdata);
static edj_t *jfn_all(edj_t *args, void *agdata);
static void   jag_all(edj_t *args, void *agdata);
static edj_t *jfn_explain(edj_t *args, void *agdata);
static void   jag_explain(edj_t *args, void *agdata);
static edj_t *jfn_writeArray(edj_t *args, void *agdata);
static void   jag_writeArray(edj_t *args, void *agdata);
static edj_t *jfn_arrayAgg(edj_t *args, void *agdata);
static void   jag_arrayAgg(edj_t *args, void *agdata);
static edj_t *jfn_objectAgg(edj_t *args, void *agdata);
static void   jag_objectAgg(edj_t *args, void *agdata);
static edj_t *jfn_join(edj_t *args, void *agdata);
static void   jag_join(edj_t *args, void *agdata);

/* A linked list of the built-in functions */
static edjfunc_t toUpperCase_jf = {NULL,            "toUpperCase","Convert a string to uppercase", 		"str:string", 			"string",	jfn_toUpperCase};
static edjfunc_t toLowerCase_jf = {&toUpperCase_jf, "toLowerCase","Convert a string to lowercase", 		"str:string", 			"string",	jfn_toLowerCase};
static edjfunc_t toMixedCase_jf = {&toLowerCase_jf, "toMixedCase","Capitalize words in a string", 		"str:string, exceptions?:string[]", "string",	jfn_toMixedCase};
static edjfunc_t simpleKey_jf   = {&toMixedCase_jf, "simpleKey","Transform a string to allow \"loose\" comparison","str:string", 		"string",	jfn_simpleKey};
static edjfunc_t substr_jf      = {&simpleKey_jf,   "substr",	"Extract part of a string",     		"str:string, start:number, length?:number","string", jfn_substr};
static edjfunc_t hex_jf         = {&substr_jf,      "hex",	"Convert an integer or string to hexadecimal",  "val:string|number, length?:number", "string",	jfn_hex};
static edjfunc_t toString_jf    = {&hex_jf,         "toString",	"Convert any value to a string",		"val:any",			"string",	jfn_toString};
static edjfunc_t String_jf      = {&toString_jf,    "String",	"Create a string",				"val:any",			"string",	jfn_toString};
static edjfunc_t isString_jf    = {&String_jf,      "isString",	"Test for String",				"val:any",			"boolean",	jfn_isString};
static edjfunc_t isArray_jf     = {&isString_jf,    "isArray",	"Test for Array",				"val:any",			"boolean",	jfn_isArray};
static edjfunc_t isTable_jf     = {&isArray_jf,     "isTable",	"Test for Table (array of objects)",		"val:any",			"boolean",	jfn_isTable};
static edjfunc_t isObject_jf    = {&isTable_jf,     "isObject",	"Test for Object",				"val:any",			"boolean",	jfn_isObject};
static edjfunc_t isNumber_jf    = {&isObject_jf,    "isNumber",	"Test for Number",				"val:any",			"boolean",	jfn_isNumber};
static edjfunc_t isInteger_jf   = {&isNumber_jf,    "isInteger","Test for Integer",				"val:any",			"boolean",	jfn_isInteger};
static edjfunc_t isNaN_jf       = {&isInteger_jf,   "isNaN",	"Test for NaN",					"val:any",			"boolean",	jfn_isNaN};
static edjfunc_t isDate_jf      = {&isNaN_jf,       "isDate",	"Test for Date String",				"val:any",			"boolean",	jfn_isDate};
static edjfunc_t isTime_jf      = {&isDate_jf,      "isTime",	"Test for Time",				"val:any",			"boolean",	jfn_isTime};
static edjfunc_t isDateTime_jf  = {&isTime_jf,      "isDateTime","Test for DateTime",				"val:any",			"boolean",	jfn_isDateTime};
static edjfunc_t isPeriod_jf    = {&isDateTime_jf,  "isPeriod",	"Test for Period",				"val:any",			"boolean",	jfn_isPeriod};
static edjfunc_t typeOf_jf      = {&isPeriod_jf,    "typeOf",	"Return a string describing the argument's data type","val:any, prevtype:string|true", "string",jfn_typeOf};
static edjfunc_t deferTypeOf_jf = {&typeOf_jf,      "deferTypeOf","Return the type of deferring used for a given array","val:any",		"string",	jfn_deferTypeOf};
static edjfunc_t blob_jf        = {&deferTypeOf_jf, "blob",	"Manipulate or convert binary data",		"data:string|array, convout?:number, convin?:number", "string|array",	jfn_blob};
static edjfunc_t sizeOf_jf      = {&blob_jf,	    "sizeOf",	"Count the internal memory bytes used by a given value", "val:any", 		"number",	jfn_sizeOf};
static edjfunc_t widthOf_jf     = {&sizeOf_jf,      "widthOf",	"Calculate the width of a string",		"str:string", 			"number",	jfn_widthOf};
static edjfunc_t heightOf_jf    = {&widthOf_jf,     "heightOf",	"Calculate the height of a string",		"str:string", 			"number",	jfn_heightOf};
static edjfunc_t levenshtein_jf = {&heightOf_jf,    "levenshtein","Measure the similarity of two strings",	"s1:string, s2:string, ignorecase?:boolean=false", "number",jfn_levenshtein};
static edjfunc_t keys_jf        = {&levenshtein_jf, "keys",	"Return the names of an object's members",	"obj:object", 			"string[]",	jfn_keys};
static edjfunc_t trim_jf        = {&keys_jf,        "trim",	"Remove leading and trailing whitespace",	"str:string", 			"string",	jfn_trim};
static edjfunc_t trimStart_jf   = {&trim_jf,        "trimStart","Remove leading whitespace",			"str:string", 			"string",	jfn_trimStart};
static edjfunc_t trimEnd_jf     = {&trimStart_jf,   "trimEnd",	"Remove trailing whitespace",			"str:string",			"string",	jfn_trimEnd};
static edjfunc_t padStart_jf    = {&trimEnd_jf,     "padStart",	"Add padding to the start of string",		"str:string, len:number, pad?:string=\" \"", "string",jfn_padStart};
static edjfunc_t padEnd_jf      = {&padStart_jf,     "padEnd",	"Add padding to the end of string",		"str:string, len:number, pad?:string=\" \"", "string",jfn_padEnd};
static edjfunc_t concat_jf      = {&padEnd_jf,       "concat",	"Concatenate arrays or stringsOne line summary","item:array|string, ...more",	"array|string",	jfn_concat};
static edjfunc_t orderBy_jf     = {&concat_jf,      "orderBy",	"Sort a table",					"tbl:table, columns:string|string[]", "table",	jfn_orderBy};
static edjfunc_t groupBy_jf     = {&orderBy_jf,     "groupBy",	"Split a table into groups",			"tbl:table, columns:string|string[]", "array",	jfn_groupBy};
static edjfunc_t flat_jf        = {&groupBy_jf,     "flat",	"Flatten nested arrays",			"arr:array, depth?:number",	"array",	jfn_flat};
static edjfunc_t slice_jf       = {&flat_jf,        "slice",	"Return part of an array or string",		"val:array|string, start:number, end?:number", "array|string", jfn_slice};
static edjfunc_t repeat_jf      = {&slice_jf,       "repeat",	"Concatenate multiple copies of the same string","str:string, count:number",	"string",	jfn_repeat};
static edjfunc_t toFixed_jf     = {&repeat_jf,      "toFixed",	"Show a given number of digits after the decimal point","num:number, precision:number", "string",jfn_toFixed};
static edjfunc_t distinct_jf    = {&toFixed_jf,     "distinct",	"Remove duplicates from an array",		"arr:array, strict?:true, columns?:string[]", "array",jfn_distinct};
static edjfunc_t unroll_jf      = {&distinct_jf,    "unroll",	"Convert nested tables into a single-layer table","tbl:table, nestlist:string|string[]", "table",jfn_unroll};
static edjfunc_t nameBits_jf    = {&unroll_jf,      "nameBits",	"Decode a bitmap",				"num:number, names:array, delim?:string", "object|string",jfn_nameBits};
static edjfunc_t keysValues_jf  = {&nameBits_jf,    "keysValues","Convert an object or table into an array of key/value pairs","val:object|table", "table",	jfn_keysValues};
static edjfunc_t charAt_jf      = {&keysValues_jf,  "charAt",	"Return a 1-character substring",		"str:string, pos?:number",	"string",	jfn_charAt};
static edjfunc_t charCodeAt_jf  = {&charAt_jf,      "charCodeAt","Return the codepoint (number) of a character","str:string, pos?:number|number[]", "number|number[]",jfn_charCodeAt};
static edjfunc_t codePointAt_jf = {&charCodeAt_jf,  "codePointAt","Convert characters in a string to Unicode code points","str:string, pos?:number|number[]", "number|number[]",	jfn_charCodeAt};
static edjfunc_t fromCharCode_jf= {&codePointAt_jf, "fromCharCode","Convert character codepoints (numbers) to a string","what:number|string|array, ...", "string",jfn_fromCharCode};
static edjfunc_t fromCodePoint_jf={&fromCharCode_jf,"fromCodePoint","Convert Unicode code points into a string","what:number|string|array, ...","string",	jfn_fromCharCode};
static edjfunc_t replace_jf     = {&fromCodePoint_jf,"replace",	"Replace the first matching text in a string",	"str:string, find:string|regex, replace:string", "string",jfn_replace};
static edjfunc_t replaceAll_jf  = {&replace_jf,     "replaceAll","Replace all instances in a string",		"str:string, find:string|regex, replace:string", "string",jfn_replaceAll};
static edjfunc_t match_jf       = {&replaceAll_jf,  "match",	"Find a match within a string",			"str:string, find:string|regex","array|null",	jfn_match};
static edjfunc_t matchAll_jf    = {&match_jf,       "matchAll",	"Find all matches within a string",		"str:string, find:string|regex","array|null",	jfn_matchAll};
static edjfunc_t includes_jf    = {&matchAll_jf,    "includes",	"Test whether an array or string contains a value", "subj:string|array, find:string|regex, ignorecase?:true", "boolean", jfn_includes};
static edjfunc_t indexOf_jf     = {&includes_jf,    "indexOf",	"Return position of first match",		"subj:string|array, find:string|regex, ignorecase?:true", "number", jfn_indexOf};
static edjfunc_t lastIndexOf_jf = {&indexOf_jf,     "lastIndexOf","Return position of last match",		"subj:string|array, find:string|regex, ignorecase?:true", "number", jfn_lastIndexOf};
static edjfunc_t startsWith_jf  = {&lastIndexOf_jf, "startsWith","Test whether a string starts with another",	"subj:string, srch:string, ignorecase?:true", "boolean",jfn_startsWith};
static edjfunc_t endsWith_jf    = {&startsWith_jf,  "endsWith",	"Test whether a string ends with another",	"subj:string, srch:string, ignorecase?:true", "boolean",jfn_endsWith};
static edjfunc_t split_jf       = {&endsWith_jf,    "split",	"Split a string into an array of substrings",	"str:string, delim?:string|regex, limit?:number", "string[]", jfn_split};
static edjfunc_t getenv_jf      = {&split_jf,       "getenv",	"Fetch the value of an environment variable",	"str:string",			"string|null",	jfn_getenv};
static edjfunc_t stringify_jf   = {&getenv_jf,      "stringify","Convert data to a JSON string",		"data:any",			"string",	jfn_stringify};
static edjfunc_t parse_jf       = {&stringify_jf,   "parse",	"Convert a JSON string to data",		"str:string",			"any",		jfn_parse};
static edjfunc_t parseInt_jf    = {&parse_jf,       "parseInt",	"Convert a string to an integer number",	"str:string",			"number",	jfn_parseInt};
static edjfunc_t parseFloat_jf  = {&parseInt_jf,    "parseFloat","Convert a string to an floating point number","str:string",			"number",	jfn_parseFloat};
static edjfunc_t find_jf	= {&parseFloat_jf,  "find",	"Do a deep search for a value",			"haystack?:array|object, needle:string|regex|number, key?:string, ignorecase?:true", "table",	jfn_find};
static edjfunc_t grep_jf	= {&find_jf,        "grep",	"Return array elements containing a given value","haystack?:table, needle:string|regex|number, key?:string, ignorecase?:true", "table",	jfn_grep};
static edjfunc_t hash_jf        = {&grep_jf,        "hash",	"Generate a hash value summarizing data",	"data:any, seed?:number", 	"number",	jfn_hash};
static edjfunc_t diff_jf        = {&hash_jf,        "diff",	"List the differences between two arrays or objects", "old:array|object, new?:array|object, style?:number=config.diffstyle", "table", jfn_diff};
static edjfunc_t common_jf      = {&diff_jf,        "common",	"Show which values occur in each array",	"columns: object, style?:number", "table", 	jfn_common};
static edjfunc_t date_jf        = {&common_jf,	    "date",	"Transform a date",				"when:string|object|number, action?:string|number|true, ...", "string|object|number",	jfn_date};
static edjfunc_t time_jf        = {&date_jf,        "time",	"Transform a time",				"when:string|object|number, action?:string|number|true, ...", "string|object|number",	jfn_time};
static edjfunc_t dateTime_jf    = {&time_jf,        "dateTime",	"Transform a dateTime",				"when:string|object|number, action?:string|number|true, ...", "string|object|number",	jfn_dateTime};
static edjfunc_t period_jf      = {&dateTime_jf,    "period",	"Transform a period",				"when:string|object|number, action?:string|number|true, ...", "string|object|number",	jfn_period};
static edjfunc_t money_jf       = {&period_jf,      "money",	"Convert a number to a money string or vice versa","in:number|string, format?:string=\"%n\"", "string|number",	jfn_money};
static edjfunc_t abs_jf         = {&money_jf,       "abs",	"Return the absolute value",			"val:number",			"number",	jfn_abs};
static edjfunc_t random_jf      = {&abs_jf,         "random",	"Return a random number",			"intbound?:number",		"number",	jfn_random};
static edjfunc_t sign_jf        = {&random_jf,      "sign",	"Return the sign of a number",			"val:number",			"number",	jfn_sign};
static edjfunc_t wrap_jf        = {&sign_jf,        "wrap",	"Wrap text to a given width",			"text:string, width?:number",	"number",	jfn_wrap};
static edjfunc_t gap_jf         = {&wrap_jf,        "gap",      "Find gaps in an array of numbers or dates/times", "arr:number[]|date[]|time[]|datetime[], mingap?:number|period", "table", jfn_gap};
static edjfunc_t sleep_jf       = {&gap_jf,         "sleep",	"Pause execution for a given duration",		"seconds:number|period",	"number",	jfn_sleep};
static edjfunc_t writeJSON_jf   = {&sleep_jf,       "writeJSON","Write data out to a JSON file",		"data:any, filename:string",	"null",		jfn_writeJSON};
static edjfunc_t netrc_jf       = {&writeJSON_jf,   "netrc",    "Extract password from ~/.netrc",		"domainname:string=null, user:string=null",	"table|null",		jfn_netrc};
static edjfunc_t dotkey_jf       = {&netrc_jf,      "dotKey",   "Manipulate \".key\" to hide/show members",	"data:any, action:string=\"\"",	"any",		jfn_dotKey};

static edjfunc_t count_jf       = {&dotkey_jf,      "count",	"Count items",					"val:any|*",			"number",	jfn_count, jag_count, sizeof(long)};
static edjfunc_t rowNumber_jf   = {&count_jf,       "rowNumber","Generate a series of incrementing numbers",	"format:string",		"number|string",jfn_rowNumber, jag_rowNumber, sizeof(int)};
static edjfunc_t min_jf         = {&rowNumber_jf,   "min",	"Find the smallest value",			"val:number|string, marker?:any","number|string|any",	jfn_min,   jag_min, sizeof(agmaxdata_t), EDJFUNC_EDJFREE | EDJFUNC_FREE};
static edjfunc_t max_jf         = {&min_jf,         "max",	"Find the largest value",			"val:number|string, marker?:any","number|string|any",	jfn_max,   jag_max, sizeof(agmaxdata_t), EDJFUNC_EDJFREE | EDJFUNC_FREE};
static edjfunc_t avg_jf         = {&max_jf,         "avg",	"Return the average (arithmetic mean)",		"num:number",			"number",	jfn_avg,   jag_avg, sizeof(agdata_t)};
static edjfunc_t sum_jf         = {&avg_jf,         "sum",	"Return the sum of a series of numbers",	"num:number",			"number",	jfn_sum,   jag_sum, sizeof(agdata_t)};
static edjfunc_t product_jf     = {&sum_jf,         "product",	"Multiply as series of numbers and return their product", "num:number",		"number",	jfn_product,jag_product, sizeof(agdata_t)};
static edjfunc_t any_jf         = {&product_jf,     "any",	"Test whether any items are true",		"bool:boolean",			"boolean",	jfn_any,   jag_any, sizeof(int)};
static edjfunc_t all_jf         = {&any_jf,         "all",	"Test whether all items are true",		"bool:boolean",			"boolean",	jfn_all,   jag_all, sizeof(int)};
static edjfunc_t explain_jf     = {&all_jf,         "explain",	"Accumulate statistics about table columns",	"tbl:table, depth:?number",	"table",	jfn_explain,jag_explain, sizeof(edj_t *), EDJFUNC_EDJFREE};
static edjfunc_t writeArray_jf  = {&explain_jf,     "writeArray","Write data out to a file as a JSON array",	"data:any, filename:?string",	"null",		jfn_writeArray,jag_writeArray, sizeof(FILE *), EDJFUNC_FCLOSE};
static edjfunc_t arrayAgg_jf    = {&writeArray_jf,  "arrayAgg",	"Build an array one element at a time",		"data:any",			"array",	jfn_arrayAgg,jag_arrayAgg, sizeof(edj_t *), EDJFUNC_EDJFREE};
static edjfunc_t objectAgg_jf   = {&arrayAgg_jf,    "objectAgg","Collect key/value pairs into a single new object", "key:string, value:any",	"object",	jfn_objectAgg,jag_objectAgg, sizeof(edj_t *), EDJFUNC_EDJFREE};
static edjfunc_t join_jf        = {&objectAgg_jf,   "join",	"Collect strings into a single long string",	"str:string, delim?:string",	"string",	jfn_join,  jag_join, sizeof(agjoindata_t),	EDJFUNC_FREE};
static edjfunc_t *funclist      = &join_jf;


/* Return the start of the function list.  You can find successive functions
 * by following each function's ->other pointer.
 */
edjfunc_t *edj_calc_function_first(void)
{
	return funclist;
}

/* Add or update an entry in the "functions" table */
void edj_calc_functions_update(edjfunc_t *fn, const char *where)
{
	edj_t	*functions, *entry, *tmp;
	int	mustsort = 0;
	edjfile_t *file;
	int	line;

	/* Find the "functions" table */
	functions = edj_by_key(edj_system, "functions");

	/* If passed NULL then add/update all functions.  This is used during
	 * initialization to add the built-ins.
	 */
	if (!fn) {
		for (fn = funclist; fn; fn = fn->other)
			edj_calc_functions_update(fn, NULL);
		goto Sort;
	}

	/* Look for an existing entry for this item.  If none, add it */
	tmp = edj_string(fn->name, -1);
	entry = edj_by_key_value(functions, "name", tmp); /* undeferred */
	edj_free(tmp);
	if (entry) {
		/* Delete everything from the entry, so we start fresh. */
		edj_t *doomed = edj_object();
		doomed->first = entry->first;
		entry->first = NULL;
		edj_free(doomed);
	} else {
		/* Create a blank entry and add it to the "functions" table */
		entry = edj_object();
		edj_append(functions, entry);

		/* If adding user functions or plugins, we need to sort it.
		 * We don't sort for each built-in function because that'd
		 * be wastefully slow; instead we sort once after all built-in
		 * functions have been added.
		 */
		if (fn->pluginname || fn->user)
			mustsort = 1;
	}

	/* Fill it in */
	edj_append(entry, edj_key("plugin", fn->pluginname ? edj_string(fn->pluginname, -1) : edj_null()));
	edj_append(entry, edj_key("name", edj_string(fn->name, -1)));
	if (fn->comment)
		edj_append(entry, edj_key("comment", edj_string(fn->comment, -1)));
	if (fn->args)
		edj_append(entry, edj_key("arguments", edj_string(fn->args, -1)));
	if (fn->returntype)
		edj_append(entry, edj_key("type", edj_string(fn->returntype, -1)));
	edj_append(entry, edj_key("command", edj_boolean(fn->jfoptions & EDJFUNC_COMMAND)));
	edj_append(entry, edj_key("builtin", edj_boolean(fn->fn != NULL)));
	edj_append(entry, edj_key("aggregate", edj_boolean(fn->agfn != NULL)));
	if (where && (file = edj_file_containing(where, &line)) != NULL) {
		edj_append(entry, edj_key("file", edj_string(file->filename, -1)));
		edj_append(entry, edj_key("line", edj_from_int(line)));
	}

	/* Keep it sorted it by name */
	if (mustsort) {
Sort:
		tmp = edj_array();
		edj_append(tmp, edj_string("name", -1));
		edj_sort(functions, tmp, 0);
		edj_free(tmp);
	}
}

/* Register a C function that can be called via edj_calc().  The function
 * should look like...
 *
 *    edj_t *myFunction(edj_t *args, void *agdata).
 *
 * ... where "args" is a EDJ_ARRAY of the actual parameter values; if invoked
 * as a member function then "this" is the first parameter.  Your function
 * should return newly allocated edj_t data, or NULL to represent the JSON
 * "null" symbol.  In particular, it should *NOT* attempt to reuse the
 * argument data in the response.  The edj_copy() function is your friend!
 * Upon return, edj_calc() will free the parameters immediately and the
 * returned value eventually.
 *
 * The agfn and agsize parameters are only for aggregate functions.  They
 * should be NULL and 0 for non-aggregate functions.  For aggregate functions,
 * agfn is a function that will be called for each item (row or array element)
 * and agsize is the amount of storage space it needs to accumulate results
 * typically sizeof(int) or something like that.  The agdata starts out all
 * zeroes.  The idea is that agfn() will accumulate data, and fn() will return
 * the final result.
 */
void edj_calc_aggregate_hook(
	const char *pluginname,
	const char *name,
	const char *comment,
	const char *args,
	const char *type,
	edj_t	   *(*fn)(edj_t *args, void *agdata),
	void       (*agfn)(edj_t *args, void *agdata),
	size_t     agsize,
	int        jfoptions)
{
	edjfunc_t *f, *scan, *lag;

	/* Round agsize up to a multiple of 8 bytes */
	if (agsize > 0)
		agsize = ((agsize - 1) | 0x7) + 1;

	/* If it's already in the table then update it */
	for (f = funclist; f; f = f->other) {
		if (!strcmp(f->name, name)) {
			f->args = (char *)args;
			f->fn = fn;
			f->agfn = agfn;
			f->agsize = agsize;
			return;
		}
	}

	/* Skip past any user-defined functions.  We want to keep user-defined
	 * functions separate from compiled functions.
	 */
	for (lag = NULL, scan = funclist; scan->user; lag = scan, scan = scan->other) {
	}

	/* Add it */
	f = malloc(sizeof(edjfunc_t));
	memset(f, 0, sizeof *f);
	f->name = (char *)name;
	f->comment = (char *)comment;
	f->args = (char *)args;
	f->returntype = (char *)type;
	f->fn = fn;
	f->agfn = agfn;
	f->agsize = agsize;
	f->jfoptions = jfoptions;
	f->pluginname = pluginname;
	f->other = scan;
	if (!lag)
		funclist = f;
	else
		lag->other = f;

	/* Update the "functions" table */
	edj_calc_functions_update(f, NULL);
}

/* Register a non-aggregate function.  "name" is the name of the function,
 * and "fn" is a pointer to the actual C function that implements it.  It
 * should look like...
 *
 *    edj_t *myFunction(edj_t *myargs, void *agdata).
 *
 * ... where myargs will be an array of actual argument values, and agdata
 * is mostly ignored, but could be a regular expression or a context pointer.
 * 
 * The "args" and "type" strings are the argument names and types, and the
 * return type; these are basically just comments.
 */
void edj_calc_function_hook(
	const char *pluginname,
	const char *name,
	const char *comment,
	const char *args,
	const char *type,
	edj_t      *(*fn)(edj_t *args, void *agdata))
{
	/* This is just a simplified interface to the aggregate adder */
	edj_calc_aggregate_hook(pluginname, name, comment, args, type, fn, NULL, 0, 0);
}

/* This function is called automatically when the program terminates.  It
 * frees user-defined functions, so that their resources won't be listed as
 * a memory leak.
 */
static void free_user_functions()
{
	edjfunc_t	*scan, *lag, *other;

	/* For each function in the list... */
	for (scan = funclist, lag = NULL; scan; scan = other) {
		/* Skip if not user-defined */
		other = scan->other;
		if (!scan->user) {
			lag = scan;
			continue;
		}

		/* Remove it from the list */
		if (lag)
			lag->other = other;
		else
			funclist = other;

		/* Free its resources */
		if (scan->pluginname)
			free((char *)scan->pluginname);
		free(scan->name);
		edj_cmd_free(scan->user);
		if (scan->comment)
			free(scan->comment);
		edj_free(scan->userparams);
		if (scan->args)
			free(scan->args);
		if (scan->returntype)
			free(scan->returntype);
		free(scan);
	}
}

/* Define or redefine a user function -- one that's defined in edj's
 * command syntax instead of C code.  Returns 0 normally, or 1 if the
 * function name matches a built-in function (and hence can't be refined).
 * The function has already been parsed by this point, so there are no other
 * errors that can occur here.
 *
 * The name, command, paramstr, and returntype arguments are expected to be
 * dynamically-allocated strings.  Use strdup() if necessary.  The comment is
 * also allowed to be NULL, if there was no comment.
 */
int edj_calc_function_user(
	char *name,
	char *comment,
	edj_t *params,
	char *paramstr,
	char *returntype,
	edjcmd_t *body,
	const char *where)
{
	edjfunc_t *fn;
	static int first = 1;
	edjfile_t *file;
	char	*pluginname;


	/* If first, then arrange for all user-defined functions to be freed
	 * when the program terminates.
	 */
	if (first) {
		first = 0;
		atexit(free_user_functions);
	}

	/* Look for an existing function to redefine */
	fn = edj_calc_function_by_name(name);
	if (!fn) {
		/* Allocate a new edjfunc_t and link it into the table */
		fn = malloc(sizeof(edjfunc_t));
		memset(fn, 0, sizeof(edjfunc_t));
		fn->other = funclist;
		funclist = fn;
	} else if (fn->fn) {
		/* Can't redefine built-ins */
		return 1;
	} else {
		/* Redefining, so discard the old details */
		if (fn->pluginname) {
			free((char *)fn->pluginname);
			fn->pluginname = NULL;
		}
		free(fn->name);
		if (fn->comment) {
			free(fn->comment);
			fn->comment = NULL;
		}
		edj_free(fn->userparams);
		if (fn->args) {
			free(fn->args);
			fn->args = NULL;
		}
		if (fn->returntype) {
			free(fn->returntype);
			fn->returntype = NULL;
		}
		edj_cmd_free(fn->user);
	}

	/* Try to find a plugin name in the filename. */
	pluginname = NULL;
	if ((file = edj_file_containing(where, NULL)) != NULL) {
		char *s = strrchr(file->filename, '/');
		if (s)
			s++;
		else
			s = file->filename;
		if (!strncmp(s, "plugin", 6)) {
			s += 6;
			char *dot = strchr(s, '.');
			if (dot) {
				size_t len = dot - s;
				pluginname = malloc(len + 1);
				strncpy(pluginname, s, len);
				pluginname[len] = '\0';
			}
		}
	}

	/* Store the new info in the edjfunc_t */
	fn->pluginname = pluginname;	/* dynamic string allocated here */
	fn->name = name;		/* dynamic string */
	fn->comment = comment;		/* dynamic string*/
	fn->userparams = params;	/* object */
	fn->args = paramstr;		/* dynamic string*/
	fn->returntype = returntype;	/* dynamic string*/
	fn->user = body;		/* edjcmd_t chain */

	/* Update the "functions" table */
	edj_calc_functions_update(fn, where);

	/* Success! */
	return 0;
}

/* Look up a function by name, and return its info */
edjfunc_t *edj_calc_function_by_name(const char *name)
{
	edjfunc_t *scan;

	/* Try case-sensitive */
	for (scan = funclist; scan; scan = scan->other) {
		if (!strcmp(name, scan->name))
			return scan;
	}

	/* Try case-insensitive */
	for (scan = funclist; scan; scan = scan->other) {
		if (!edj_mbs_casecmp(name, scan->name))
			return scan;
	}

	/* Try abbreviation, if the name is more than 1 letter long */
	if (edj_mbs_len(name) > 1) {
		for (scan = funclist; scan; scan = scan->other) {
			if (!edj_mbs_abbrcmp(name, scan->name))
				return scan;
		}
	}

	return NULL;
}

/***************************************************************************
 * Everything below this is C functions that implement edj functions.      *
 * We'll start with the non-aggregate functions.  These are jfn_xxxx() C   *
 * functions.  They're passed an agdata parameter but they ignore it.      *
 * The aggregate functions are defined later in this file.                 *
 ***************************************************************************/

/* toUpperCase(str) returns an uppercase version of str */
static edj_t *jfn_toUpperCase(edj_t *args, void *agdata)
{
	edj_t  *tmp;

	/* If null, return a copy of it */
	if (edj_is_null(args->first))
		return edj_copy(args->first);

	/* If string, make a copy.  If not a string then use toString on it. */
	if (args->first->type == EDJ_STRING)
		tmp = edj_string(args->first->text, -1);
	else
		tmp = jfn_toString(args, agdata);

	/* Convert to uppercase */
	edj_mbs_toupper(tmp->text);

	/* Return it */
	return tmp;
}

/* toLowerCase(str) returns a lowercase version of str */
static edj_t *jfn_toLowerCase(edj_t *args, void *agdata)
{
	edj_t  *tmp;

	/* If null, return a copy of it */
	if (edj_is_null(args->first))
		return edj_copy(args->first);

	/* If string, make a copy.  If not a string then use toString on it. */
	if (args->first->type == EDJ_STRING)
		tmp = edj_string(args->first->text, -1);
	else
		tmp = jfn_toString(args, agdata);

	/* Convert to uppercase */
	edj_mbs_tolower(tmp->text);

	/* Return it */
	return tmp;
}

/* to MixedCase(str, exceptions */
static edj_t *jfn_toMixedCase(edj_t *args, void *agdata)
{
	edj_t	*tmp;

	/* If null, return a copy of it */
	if (edj_is_null(args->first))
		return edj_copy(args->first);

	/* If string, make a copy.  If not a string then use toString on it. */
	if (args->first->type == EDJ_STRING)
		tmp = edj_string(args->first->text, -1);
	else
		tmp = jfn_toString(args, agdata);

	/* Convert to mixedcase */
	edj_mbs_tomixed(tmp->text, args->first->next); /* undeferred */

	/* Return it */
	return tmp;

}

/* simpleKey(str) returns a simplified version of str.  This gives scripts
 * a way to access the function that edj uses for doing case-insensitive
 * member lookups.
 */
static edj_t *jfn_simpleKey(edj_t *args, void *agdata)
{
	edj_t  *tmp;

	/* If null, return a copy of it */
	if (edj_is_null(args->first))
		return edj_copy(args->first);

	/* If string, make a copy.  If not a string then use toString on it. */
	if (args->first->type == EDJ_STRING)
		tmp = edj_string(args->first->text, -1);
	else
		tmp = jfn_toString(args, agdata);

	/* Simplify it.  Note that we do this in-place. */
	edj_mbs_simple_key(tmp->text, tmp->text);

	/* Return it */
	return tmp;
}


/* substr(str, start, len) returns a substring */
static edj_t *jfn_substr(edj_t *args, void *agdata)
{
	const char    *str;
	int	istart;
	size_t  len, start, limit;

	/* If not a string or no other parameters, just return null */
	if (args->first->type != EDJ_STRING || !args->first->next) /* undeferred */
		return edj_error_null(NULL, "substrStr:substr() requires a string");
	str = args->first->text;

	/* Get the length of the string.  We'll need that to adjust bounds */
	len = edj_mbs_len(str);

	/* Get the starting position */
	if (args->first->next->type != EDJ_NUMBER) /* undeferred */
		return edj_error_null(NULL, "substrPos:substr() position must be a number");
	istart = edj_int(args->first->next); /* undeferred */
	if (istart < 0 && istart + len >= 0)
		start = len + istart;
	else if (istart < 0 || istart > len)
		start = len;
	else
		start = istart;

	/* Get the length limit */
	if (!args->first->next->next) /* undeferred */
		limit = len - start; /* all the way to the end */
	else if (args->first->next->next->type != EDJ_NUMBER) /* undeferred */
		return edj_error_null(NULL, "substrLen:substr() length must be a number");
	else {
		limit = edj_int(args->first->next->next); /* undeferred */
		if (start + limit > len)
			limit = len - start;
	}

	/* Find the substring.  This isn't trivial with multibyte chars */
	str = edj_mbs_substr(str, start, &limit);

	/* Copy the substring into a new edj_t */
	return edj_string(str, limit);
}

/* hex(arg) converts strings into a series of hex digits, or numbers into hex
 * optionally padded with leading 0's.
 */
static edj_t *jfn_hex(edj_t *args, void *agdata)
{
	edj_t  *result;
	char    *str;
	int     len;
	size_t	size;
	long    n;

	if (args->first->type == EDJ_STRING) {
		/* Allocate a big enough string */
		str = args->first->text;
		result = edj_string("", strlen(str) * 2);

		/* Convert each byte of the string to hex */
		for (len = 0; str[len]; len++)
			snprintf(&result->text[2 * len], 3, "%02x", str[len] & 0xff);

		/* Return that */
		return result;
	} else if (args->first->type == EDJ_NUMBER) {
		/* Get the args, including length */
		n = edj_int(args->first);
		len = 0;
		if (args->first->next && args->first->next->type == EDJ_NUMBER) /* undeferred */
			len = edj_int(args->first->next); /* undeferred */
		if (len < 0)
			len = 0;

		/* Allocate the return buffer -- probably bigger than we need,
		 * but not by much.*/
		size = len ? len : n < 0xffffffffff ? 12 : 2 + sizeof(n) * 2;
		result = edj_string("", size);

		/* Fill it */
		if (len == 0)
			snprintf(result->text, size + 1, "0x%lx", n);
		else
			snprintf(result->text, size + 1, "%0*lx", len, n);

		return result;
	}
	return edj_error_null(NULL, "hex:%s() only works on numbers or strings", "hex");
}

/* toString(arg) converts arg to a string */
static edj_t *jfn_toString(edj_t *args, void *agdata)
{
	char    *tmpstr;
	edj_t  *tmp;

	/* If already a string, return a copy of it as-is */
	if (args->first->type == EDJ_STRING)
		return edj_copy(args->first);

	/* If boolean or non-binary number, convert its text to a string. */
	if (args->first->type == EDJ_BOOLEAN
	 || (args->first->type == EDJ_NUMBER && args->first->text[0] != '\0'))
		return edj_string(args->first->text, -1);

	/* If null, return "null" */
	if (args->first->type == EDJ_NULL)
		return edj_string("null", 4);

	/* For anything else, use edj_serialize() */
	tmpstr = edj_serialize(args->first, 0);
	tmp = edj_string(tmpstr, -1);
	free(tmpstr);
	return tmp;
}

static edj_t *jfn_isString(edj_t *args, void *agdata)
{
	return edj_boolean(args->first->type == EDJ_STRING);
}

static edj_t *jfn_isObject(edj_t *args, void *agdata)
{
	return edj_boolean(args->first->type == EDJ_OBJECT);
}

static edj_t *jfn_isArray(edj_t *args, void *agdata)
{
	return edj_boolean(args->first->type == EDJ_ARRAY);
}

static edj_t *jfn_isTable(edj_t *args, void *agdata)
{
	return edj_boolean(edj_is_table(args->first));
}

static edj_t *jfn_isNumber(edj_t *args, void *agdata)
{
	return edj_boolean(args->first->type == EDJ_NUMBER);
}

static edj_t *jfn_isInteger(edj_t *args, void *agdata)
{
	double d;

	if (args->first->type != EDJ_NUMBER)
		return edj_boolean(0);
	if (args->first->text[0] == '\0' && args->first->text[1] == 'i')
		return edj_boolean(1);
	d = edj_double(args->first);
	return edj_boolean(d == (int)d);
}

static edj_t *jfn_isNaN(edj_t *args, void *agdata)
{
	return edj_boolean(args->first->type != EDJ_NUMBER);
}

static edj_t *jfn_isDate(edj_t *args, void *agdata)
{
	return edj_boolean(edj_is_date(args->first));
}

static edj_t *jfn_isTime(edj_t *args, void *agdata)
{
	return edj_boolean(edj_is_time(args->first));
}

static edj_t *jfn_isDateTime(edj_t *args, void *agdata)
{
	return edj_boolean(edj_is_datetime(args->first));
}

static edj_t *jfn_isPeriod(edj_t *args, void *agdata)
{
	return edj_boolean(edj_is_period(args->first));
}

/* typeOf(data) returns a string identifying the data's type */
static edj_t *jfn_typeOf(edj_t *args, void *agdata)
{
	char	*type, *mixed;
	if (!args->first->next || (args->first->next->type == EDJ_BOOLEAN && *args->first->next->text == 'f')) /* undeferred */
		type = edj_typeof(args->first, 0);
	else {
		type = edj_typeof(args->first, 1);
		if (args->first->next->type == EDJ_STRING) { /* undeferred */
			mixed = edj_mix_types(args->first->next->text, type); /* undeferred */
			if (mixed)
				type = mixed;
		}
	}
	return edj_string(type, -1);
}

/* deferTypeOf(array) returns a string identifying the type of deferring that
 * an array is using.  This usually indicates the source of the array (file,
 * blob, elipsis, etc.)  Returns NULL if not a deferred array.
 */
static edj_t *jfn_deferTypeOf(edj_t *args, void *agdata)
{
	edjdef_t *def;

	/* If not a deferred array, return null */
	if (!edj_is_deferred_array(args->first))
		return edj_null();

	/* The type is stored in the EDJ_DEFER node */
	def = (edjdef_t *)args->first->first;
	return edj_string(def->fns->desc, -1);
}


/* Estimate the memory usage of an edj_t datum */
static edj_t *jfn_sizeOf(edj_t *args, void *agdata)
{
	return edj_from_int(edj_sizeof(args->first));
}

/* Estimate the width of a string.  Some characters may be wider than others,
 * even in a fixed-pitch font.
 */
static edj_t *jfn_widthOf(edj_t *args, void *agdata)
{
	char *numstr;
	int  width;

	switch (args->first->type) {
	case EDJ_NUMBER:
		/* Is the number in binary format? */
		if (args->first->text[0] == 0) {
			/* Convert from binary to string, and check that */
			numstr = edj_serialize(args->first, NULL);
			width = strlen(numstr); /* number width is easy */
			free(numstr);
			return edj_from_int(width);
		}
		/* else number is in text form so fall through... */
	case EDJ_STRING:
	case EDJ_BOOLEAN:
		return edj_from_int(edj_mbs_width(edj_text(args->first)));
	default:
		return NULL;
	}
}

/* Return the height of a string.  This is 1 plus the number of newlines,
 * except that if the string ends with a newline then that one doesn't count.
 */
static edj_t *jfn_heightOf(edj_t *args, void *agdata)
{
	switch (args->first->type) {
	case EDJ_NULL:
	case EDJ_BOOLEAN:
	case EDJ_NUMBER:
	case EDJ_OBJECT:
	case EDJ_ARRAY:
		return edj_from_int(1);

	case EDJ_STRING:
		return edj_from_int(edj_mbs_height(args->first->text));

	case EDJ_BADTOKEN:
	case EDJ_NEWLINE:
	case EDJ_ENDOBJECT:
	case EDJ_ENDARRAY:
	case EDJ_DEFER:
	case EDJ_KEY:
		/* can't happen */
		abort();
	}
	return edj_null(); /* to keep the compiler happy */
}

/* Return the Levenshtein edit distance between two strings */
static edj_t *jfn_levenshtein(edj_t *args, void *agdata)
{
	/* Check arguments */
	if (args->first->type != EDJ_STRING
	 || !args->first->next
	 || args->first->next->type != EDJ_STRING
	 || (args->first->next->next &&
		(args->first->next->next->type != EDJ_BOOLEAN || args->first->next->next->next)))
		return edj_error_null(NULL, "lev:The %s() function takes two strings and optionally a boolean", "levenshtein");

	/* Do it */
	return edj_from_int(edj_mbs_levenshtein(args->first->text, args->first->next->text, edj_is_true(args->first->next->next)));
}

/* keys(obj) returns an array of key names, as strings */
static edj_t *jfn_keys(edj_t *args, void *agdata)
{
	edj_t *result = edj_array();
	edj_t *scan;

	/* This only really works on objects */
	if (args->first->type == EDJ_OBJECT) {
		/* For each member... */
		for (scan = args->first->first; scan; scan = scan->next) { /* undeferred */
			assert(scan->type == EDJ_KEY);
			/* Append its name to the result as a string */
			edj_append(result, edj_string(scan->text, -1));
		}
	}
	return result;
}

static edj_t *help_trim(edj_t *args, int start, int end, char *name)
{
	char	*substr;
	size_t	len;

	/* This only works on non-strings */
	if (args->first->type != EDJ_STRING)
		return edj_error_null(NULL, "trim:The %s function only works on strings", name);

	/* Get the string to trim */
	substr = args->first->text;

	/* Trim leading spaces */
	if (start)
		while (*substr == ' ')
			substr++;

	/* Trim trailing spaces */
	len = strlen(substr);
	if (end)
		while (len > 0 && substr[len - 1] == ' ')
			len--;

	/* Return the trimmed substring */
	return edj_string(substr, len);
}

/* trim(str) returns a string with leading and trailing spaces removed */
static edj_t *jfn_trim(edj_t *args, void *agdata)
{
	return help_trim(args, 1, 1, "trim");
}

/* trimStart(str) returns a string with leading spaces removed */
static edj_t *jfn_trimStart(edj_t *args, void *agdata)
{
	return help_trim(args, 1, 0, "trimStart");
}

/* trimEnd(str) returns a string with trailing spaces removed */
static edj_t *jfn_trimEnd(edj_t *args, void *agdata)
{
	return help_trim(args, 0, 1, "trimEnd");
}

/* This implements most of the logic for padStart() and padEnd() */
static edj_t *help_pad(edj_t *args, int side, const char *name)
{
	const char *str;	/* the string to pad */
	int	length;		/* desired length of the output string */
	const char *padstr;	/* The padding to use */
	size_t	len, padlen;
	edj_t	*result;

	/* Check args */
	if (args->first->type != EDJ_STRING)
		return edj_error_null(NULL, "padSubject:The %s() function can only pad strings", name);
	str = args->first->text;
	if (!args->first->next || args->first->next->type != EDJ_NUMBER)
		return edj_error_null(NULL, "padLength:The %s() function's width must be a number", name);
	length = edj_int(args->first->next);
	if (args->first->next->next && args->first->next->next->type != EDJ_STRING)
		return edj_error_null(NULL, "padLength:The %s() function' pad must be a string", name);
	else if (args->first->next->next)
		padstr = args->first->next->next->text;
	else
		padstr = " ";

	/* Get the current length of the string.  If long enough, return it
	 * unchanged.
	 */
	len = edj_mbs_len(str);
	if (length <= len || !*padstr)
		return edj_copy(args->first);

	/* Otherwise we need to copy it into a buffer.  Since UTF-8 characters
	 * never take more than 4 bytes per character, we can allocate allocate
	 * a buffer big enough for any padded string.
	 */
	char buf[length * 4 + 1];
	*buf = '\0';
	length -= len;

	/* Generate the padding.  Also copy the subject string into the buf
	 * either before or after the padding.
	 */
	if (side)
		strcpy(buf, str);
	padlen = edj_mbs_len(padstr);
	while (length >= padlen) {
		strcat(buf, padstr);
		length -= padlen;
	}
	if (length > 0) {
		size_t limit = length;
		edj_mbs_substr(padstr, 0, &limit);
		strncat(buf, padstr, limit);
	}
	if (!side)
		strcat(buf, str);

	/* Convert it to an edj_t string.  Clean up and return it */
	result = edj_string(buf, -1);
	return result;
}

/* padStart(str,len,pad) pads a the start of a string */
static edj_t *jfn_padStart(edj_t *args, void *agdata)
{
	return help_pad(args, 0, "padStart");
}

/* padEnd(str,len,pad) pads a the end of a string */
static edj_t *jfn_padEnd(edj_t *args, void *agdata)
{
	return help_pad(args, 1, "padEnd");
}



/* Combine multiple arrays to form one long array, or multiple strings to
 * form one long string.
 */
static edj_t *jfn_concat(edj_t *args, void *agdata)
{
	edj_t  *scan, *elem;
	edj_t  *result;
	size_t	len;
	char	*build;

	/* Are we doing arrays or strings? */
	if (args->first->type == EDJ_ARRAY) {
		/* Arrays -- make sure everything is an array */
		for (scan = args->first->next; scan; scan = scan->next) { /* undeferred */
			if (scan->type != EDJ_ARRAY && scan->type != EDJ_NULL)
				goto BadMix;
		}

		/* Start with an empty array */
		result = edj_array();

		/* Append the elements of all arrays */
		for (scan = args->first; scan; scan = scan->next) { /* undeferred */
			if (scan->type == EDJ_NULL)
				continue;
			for (elem = edj_first(scan); elem; elem = edj_next(elem))
				edj_append(result, edj_copy(elem));
		}
	} else {
		/* Strings -- Can't handle objects/arrays but other types okay.
		 * Also, count the length of the combined string, in bytes.
		 */
		for (len = 0, scan = args->first; scan; scan = scan->next) { /* undeferred */
			if (scan->type == EDJ_ARRAY || scan->type == EDJ_OBJECT)
				goto BadMix;
			if (scan->type == EDJ_STRING || scan->type == EDJ_BOOLEAN || (scan->type == EDJ_NUMBER && *scan->text))
				len += strlen(scan->text);
			else if (scan->type == EDJ_NUMBER)
				len += 20; /* just a guess */
		}

		/* Allocate a result string with enough space */
		result = edj_string("", len);

		/* Append all of the strings together */
		for (build = result->text, scan = args->first; scan; scan = scan->next) { /* undeferred */
			if (scan->type == EDJ_NULL)
				continue;
			else if (scan->type == EDJ_NUMBER && !*scan->text) {
				if (scan->text[1] == 'i')
					snprintf(build, len, "%i", EDJ_INT(scan));
				else
					snprintf(build, len, "%.*g", edj_format_default.digits, EDJ_DOUBLE(scan));
			} else
				strcpy(build, scan->text);
			build += strlen(build);
		}
	}

	/* Return the result */
	return result;

BadMix:
	return edj_error_null(NULL, "concat:%s() works on arrays or strings, not a mixture", "concat");
}

/* orderBy(arr, sortlist) - Sort an array of objects */
edj_t *jfn_orderBy(edj_t *args, void *agdata)
{
	edj_t *result, *order;
	edj_t arraybuf;

	/* Extract "order" from args */
	order = args->first->next; /* undeferred */
	if (order && order->type == EDJ_STRING) {
		arraybuf.type = EDJ_ARRAY;
		arraybuf.first = order;
		order = &arraybuf;
	}

	/* First arg must be a table (array of objects).  Second arg must be
	 * an array of fields and "true" for descending
	 */
	if (!edj_is_table(args->first) || !order || order->type != EDJ_ARRAY || !order->first)
		return edj_error_null(NULL, "orderBy:%s() requires a table and an array of keys", "orderBy");

	/* Sort a copy of the table */
	result = edj_copy(args->first);
	edj_sort(result, order, 0);
	return result;
}

/* groupBy(arr, sortlist) - group table elements via row members */
edj_t *jfn_groupBy(edj_t *args, void *agdata)
{
	edj_t *result;

	/* Must be at least 2 args.  First must be a table (array of objects).
	 * Second must be array, hopefully of strings
	 */
	if (!edj_is_table(args->first)
	 || !args->first->next /* undeferred */
	 || (args->first->next->type != EDJ_ARRAY && args->first->next->type != EDJ_STRING)) /* undeferred */
		return NULL;
	result = edj_copy(args->first);
	edj_sort(result, args->first->next, 1); /* undeferred */

	/* If a third arg is given, then append an empty object to trigger a
	 * totals line when the @ ot @@ operator is used.
	 */
	if (result
	 && result->type == EDJ_ARRAY
	 && args->first->next->next) { /* undeferred */
		edj_t *totals = edj_object();
		if (args->first->next->next->type == EDJ_STRING) { /* undeferred */
			/* find the first field name */
			edj_t *name = args->first->next; /* undeferred */
			char *text, *dot;
			if (name->type == EDJ_ARRAY)
				name = name->first;
			while (name && name->type != EDJ_STRING)
				name = name->next; /* undeferred */
			dot = name ? strrchr(name->text, '.') : NULL;
			text = dot ? dot + 1 : name->text;
			if (name)
				edj_append(totals, edj_key(text, edj_copy(args->first->next->next))); /* undeferred */
			edj_append(result, totals);
		} else if (edj_is_true(args->first->next->next)) /* undeferred */
			edj_append(result, totals);
		else
			edj_free(totals);
	}

	/* Return the result */
	return result;
}

/* flat(arr, depth) - ungroup array elements */
edj_t *jfn_flat(edj_t *args, void *agdata)
{
	int	depth;
	if (args->first->next && args->first->next->type == EDJ_NUMBER) /* undeferred */
		depth = edj_int(args->first->next); /* undeferred */
	else
		depth = -1;
	return edj_array_flat(args->first, depth);
}

/* slice(arr/str, start, end) - return part of an array or string */
edj_t *jfn_slice(edj_t *args, void *agdata)
{
	int	start, end;
	size_t	srclength;
	edj_t	*result, *scan;
	const char	*str, *strend;

	/* If first param isn't an array or string, then return null */
	if (args->first->type == EDJ_ARRAY)
		srclength = edj_length(args->first);
	else if (args->first->type == EDJ_STRING)
		srclength = edj_mbs_len(args->first->text);
	else
		return NULL;

	/* Get the start and end parameters */
	if (!args->first->next || args->first->next->type != EDJ_NUMBER) { /* undeferred */
		/* No endpoints, why bother? */
		start = 0, end = srclength; /* the whole array/string */
	} else {
		/* We at least have a start */
		start = edj_int(args->first->next); /* undeferred */
		if (start < 0)
			start += srclength;
		if (start < 0)
			start = 0;

		/* Do we also have an end? */
		if (!args->first->next->next || args->first->next->next->type != EDJ_NUMBER) { /* undeferred */
			end = srclength;
		} else {
			end = edj_int(args->first->next->next); /* undeferred */
			if (end < 0)
				end += srclength;
			if (end < start)
				end = start;
		}
	}

	/* Now that we have the endpoints, do it! */
	if (args->first->type == EDJ_ARRAY) {
		/* Copy the slice to a new array */
		result = edj_array();
		for (scan = edj_by_index(args->first, start); scan && start < end; start++, scan = edj_next(scan)) { /* undeferred */
			edj_append(result, edj_copy(scan));
		}
		edj_break(scan);
	} else { /* EDJ_STRING */
		str = edj_mbs_substr(args->first->text, start, NULL);
		strend = edj_mbs_substr(args->first->text, end, NULL);
		result = edj_string(str, strend - str);
	}

	return result;
}

/* repeat(str, qty) Concatenate qty copies of str */
static edj_t *jfn_repeat(edj_t *args, void *agdata)
{
	int	len;
	int	count;
	edj_t	*result;
	char	*end;

	/* Requires a string and a number */
	if (args->first->type != EDJ_STRING || !args->first->next || args->first->next->type != EDJ_NUMBER) /* undeferred */
		return NULL;

	/* Get the quantity */
	count = edj_int(args->first->next); /* undeferred */
	if (count < 0)
		return NULL;

	/* Allocate the result, with room for the repeated text */
	len = (int)strlen(args->first->text);
	result = edj_string("", count * len);

	/* Copy qty copies of the string into it */
	for (end = result->text; count > 0; end += len, count--) {
		strncpy(end, args->first->text, len);
	}
	*end = '\0';

	/* Done! */
	return result;
}

/* toFixed(num, digits) Format a number with the given digits after the decimal */
static edj_t *jfn_toFixed(edj_t *args, void *agdata)
{
	double	num;
	int	digits;
	char	buf[100];

	/* Requires two numbers */
	if (args->first->type != EDJ_NUMBER || !args->first->next || args->first->next->type != EDJ_NUMBER) /* undeferred */
		return NULL;

	num = edj_double(args->first);
	digits = edj_int(args->first->next); /* undeferred */
	snprintf(buf, sizeof buf, "%.*f", digits, num);
	return edj_string(buf, -1);
}

/* Eliminate duplicates from an array */
static edj_t *jfn_distinct(edj_t *args, void *agdata)
{
	int	bestrict = 0;
	edj_t	*fieldlist = NULL;
	edj_t	pretendArray;
	edj_t	*result, *scan, *prev;

	/* If not an array, or empty, return it unchanged */
	if (args->first->type != EDJ_ARRAY || !args->first->first)
		return edj_copy(args->first);

	/* Check for a "strict" flag or field list as the second parameter */
	fieldlist = args->first->next; /* undeferred */
	if (fieldlist) {
		if (fieldlist->type == EDJ_BOOLEAN && edj_is_true(fieldlist)) {
			bestrict = 1;
			fieldlist = fieldlist->next; /* undeferred */
		}
		if (fieldlist && fieldlist->type == EDJ_STRING) {
			/* Fieldlist is supposed to be an array of strings.
			 * If we're given a single string instead of an array,
			 * then treat it like an array.
			 */
			pretendArray.type = EDJ_ARRAY;
			pretendArray.first = fieldlist;
			fieldlist = &pretendArray;
		}
	}

	/* Start building a new array with unique items. */
	result = edj_array();

	/* Separate methods for strict vs. non-strict */
	if (bestrict) {
		/* Strict!  We want to compare each prospective element against
		 * all elements currently in the result, and add only if new.
		 */

		/* First element is always added */
		scan = edj_first(args->first);
		prev = edj_copy(scan);
		edj_append(result, prev);

		/* For each element after the first... */
		for (scan = edj_next(scan); scan; scan = edj_next(scan)) {
			/* Check for a match anywhere in the result so far */
			for (prev = edj_first(result); prev; prev = edj_next(prev)) {
				if (fieldlist && prev->type == EDJ_OBJECT && scan->type == EDJ_OBJECT) {
					if (edj_compare(prev, scan, fieldlist) == 0)
						break;
				} else {
					if (edj_equal(prev, scan))
						break;
				}
			}
			edj_break(prev);

			/* If nothing already in the list matched, add it */
			if (!prev)
				edj_append(result, edj_copy(scan));
		}
	} else {
		/* Non-strict!  We just compare each prospective element
		 * against the one that preceded it.
		 */

		/* First element is always added */
		scan = edj_first(args->first);
		prev = edj_copy(scan);
		edj_append(result, prev);

		/* for each element after the first... */
		for (scan = edj_next(scan); scan; scan = edj_next(scan)) {
			/* If it matches the previous item, skip */
			if (fieldlist && prev->type == EDJ_OBJECT && scan->type == EDJ_OBJECT) {
				if (edj_compare(prev, scan, fieldlist) == 0)
					continue;
			} else {
				if (edj_equal(prev, scan))
					continue;
			}

			/* New, so add it */
			prev = edj_copy(scan);
			edj_append(result, prev);
		}
	}

	/* Return the resulting array */
	return result;
}

/* Unroll nested tables */
edj_t *jfn_unroll(edj_t *args, void *agdata)
{
	return edj_unroll(args->first, args->first->next); /* undeferred */
}

edj_t *jfn_nameBits(edj_t *args, void *agdata)
{
	int	inbits;
	int	pos, nbits;
	edj_t	*result;
	edj_t	*names;
	char	*delim;

	/* Check the args */
	if (args->first->type != EDJ_NUMBER
	 || !args->first->next /* undeferred */
	 || args->first->next->type != EDJ_ARRAY) /* undeferred */
		return NULL;

	/* Extract arguments */
	inbits = edj_int(args->first);
	names = args->first->next; /* undeferred */
	delim = NULL;
	if (args->first->next->next /* undeferred */
	 && args->first->next->next->type == EDJ_STRING) /* undeferred */
		delim = args->first->next->next->text; /* undeferred */

	/* If the bits value is negative, use all-1's */
	if (inbits < 0)
		inbits = ~0;

	/* Start with an empty object */
	result = edj_object();

	/* Scan the bits... */
	for (pos = 0, names = edj_first(names); names; pos += nbits, names = edj_next(names)) {
		/* Single bit? */
		if (names->type == EDJ_STRING) {
			nbits = 1;
			if (inbits & (1 << pos))
				edj_append(result, edj_key(names->text, edj_from_int(1 << pos)));
		} else if (names->type == EDJ_ARRAY && names->first) {
			/* Figure out which bits we need for this array */
			int length = edj_length(names);
			int mask, i;
			edj_t *elem;
			for (nbits = 1; length > (1 << nbits); nbits++) {
			}
			mask = (1 << nbits) - 1;

			/* Choose an index.  We want to skip 0x00 by default
			 * so the first name in the names subarray is 0x01.
			 */
			i = ((inbits >> pos) - 1) & mask;

			/* Look it up.  If missing or not a string, then it
			 * is just a placeholder.  But for strings, add a
			 * member to the result.
			 */
			elem = edj_by_index(names, i);
			if (elem && elem->type == EDJ_STRING)
				edj_append(result, edj_key(elem->text, edj_from_int(inbits & (mask << pos))));
			edj_break(elem);
		} else /* basically a placeholder for a "do not care" bit */ {
			nbits = 1;
		}
	}

	/* If we were given a delimiter, we should extract the keys from the
	 * member and join them to form a single string.
	 */
	if (delim) {
		/* Count the lengths of the names and delimiters */
		size_t	len = 0;
		size_t	delimlen = strlen(delim);
		edj_t	*member, *str;
		for (member = result->first; member; member = member->next) { /* object */
			len += strlen(member->text);
			if (member->next) /* object */
				len += delimlen;
		}

		/* Collect the names in a string */
		str = edj_string("", len);
		for (member = result->first; member; member = member->next) { /* object */
			strcat(str->text, member->text);
			if (member->next) /* object */
				strcat(str->text, delim);
		}

		/* Use the string as the result, instead of the object */
		edj_free(result);
		result = str;
	}

	return result;
}

/* Return an array of {key,value} objects, from a given object */
static edj_t *keysValuesHelper(edj_t *obj)
{
	edj_t	*array, *scan, *pair;

	/* Start with an empty array */
	array = edj_array();

	/* Add a {name,value} pair for each member of obj */
	for (scan = obj->first; scan; scan = scan->next) { /* object */
		pair = edj_object();
		edj_append(pair, edj_key("key", edj_string(scan->text, -1)));
		edj_append(pair, edj_key("value", edj_copy(scan->first)));
		edj_append(array, pair);
	}

	/* Return the array */
	return array;
}

/* Convert an object into an array of {name,value} objects.  Or if passed a
 * table instead of an object, then output a grouped array of {name,value}
 * objects.
 */
static edj_t *jfn_keysValues(edj_t *args, void *agdata)
{
	edj_t	*scan, *result;

	if (args->first->type == EDJ_OBJECT) {
		/* Single object is easy */
		return keysValuesHelper(args->first);
	} else if (edj_is_table(args->first)) {
		/* For a table, we want to return a grouped array -- that is,
		 * an array of arrays, where each embedded array represents a
		 * single row from the argument table.
		 */
		result = edj_array();
		for (scan = args->first->first; scan; scan = scan->next) /* undeferred */
			edj_append(result, keysValuesHelper(scan));
		return result;
	}
	return NULL;
}

/* Return a single-character substring */
static edj_t *jfn_charAt(edj_t *args, void *agdata)
{
	const char	*pos;
	size_t	size;

	/* The first argument must be a non-empty string */
	if (args->first->type != EDJ_STRING || !*args->first->text)
		return NULL;

	/* Single number?  No subscript given? */
	if (!args->first->next || args->first->next->type == EDJ_NUMBER) { /* undeferred */
		/* Get the position of the character */
		size = 1;
		if (args->first->next) /* undeferred */
			pos = edj_mbs_substr(args->first->text, edj_int(args->first->next), &size); /* undeferred */
		else /* no character offset given, so use first character */
			pos = edj_mbs_substr(args->first->text, 0, &size);

		/* If end of string, return null */
		if (!*pos)
			return NULL;

		/* Return it as a string */
		return edj_string(pos, size);
	}

	return NULL;
}

/* Return the character at a given index, as a number. */
static edj_t *jfn_charCodeAt(edj_t *args, void *agdata)
{
	const char	*pos;
	wchar_t	wc;
	edj_t	*scan, *result;
	int	in;

	/* The first argument must be a string */
	if (args->first->type != EDJ_STRING)
		return NULL;

	/* Single number?  No subscript given? */
	if (!args->first->next || args->first->next->type == EDJ_NUMBER) { /* undeferred */
		/* Get the position of the character */
		if (args->first->next) /* undeferred */
			pos = edj_mbs_substr(args->first->text, edj_int(args->first->next), NULL); /* undeferred */
		else /* no character offset given, so use first character */
			pos = args->first->text;

		/* Convert the character from UTF-8 to wchar_t */
		(void)mbtowc(&wc, pos, MB_CUR_MAX);
		if (wc == 0xffff)
			wc = 0;

		/* Return it as an integer */
		return edj_from_int((int)wc);
	}

	/* Array? */
	if (args->first->next->type == EDJ_ARRAY) {
		/* Start with an empty array */
		result = edj_array();

		/* Scan the arg2 array for numbers. */
		for (scan = edj_first(args->first->next); scan; scan = edj_next(scan)) { /* undeferred */
			if (scan->type == EDJ_NUMBER) {
				/* Find the position of the character */
				pos = edj_mbs_substr(args->first->text, edj_int(scan), NULL);

				/* Convert the character from UTF-8 to wchar_t */
				(void)mbtowc(&wc, pos, MB_CUR_MAX);
				if (wc == 0xffff)
					wc = 0;

				/* Add it to the array */
				edj_append(result, edj_from_int((int)wc));
			}
		}

		/* Return the result */
		return result;
	}

	/* Boolean "true"? */
	if (args->first->next->type == EDJ_BOOLEAN && edj_is_true(args->first->next)) {
		/* Start with an empty array */
		result = edj_array();

		/* For each character... */
		for (pos = args->first->text; *pos; pos += in) {
			/* Convert the character from UTF-8 to wchar_t */
			in = mbtowc(&wc, pos, MB_CUR_MAX);
			if (in <= 0)
				break;
			if (wc == 0xffff)
				wc = 0;

			/* Add it to the array */
			edj_append(result, edj_from_int((int)wc));
		}

		/* Return the result */
		return result;
	}

	/* Nope.  Fail due to bad arguments */
	return NULL;
}

/* This helper function returns a number like edj_int() except that if the
 * number is 0 then it returns 0xffff.  This is handy because edjcalc uses
 * U+ffff to represent the 0 byte.
 */
static int fromCharCodeGetWC(edj_t *scan)
{
	int c = edj_int(scan);
	if (c == 0)
		return 0xffff;
	return c;
}

/* Return a string generated from character codepoints. */
static edj_t *jfn_fromCharCode(edj_t *args, void *agdata)
{
	size_t len;
	edj_t	*scan, *elem;
	char	dummy[MB_CUR_MAX];
	int	in;
	edj_t	*result;
	char	*s;

	/* Count the length.  Note that some codepoints require multiple bytes */
	for (len = 0, scan = args->first; scan; scan = scan->next) { /* undeferred */
		if (scan->type == EDJ_NUMBER) {
			in = wctomb(dummy, fromCharCodeGetWC(scan));
			if (in > 0)
				len += in;
		} else if (scan->type == EDJ_ARRAY) {
			for (elem = edj_first(scan); elem; elem = edj_next(elem)) {
				in = wctomb(dummy, fromCharCodeGetWC(elem));
				if (in > 0)
					len += in;
			}
		} else if (scan->type == EDJ_STRING) {
			len += strlen(scan->text);
		}
	}

	/* Allocate a big enough EDJ_STRING.  Note that "len" does not need
	 * to allow for the '\0' that edj_string() adds after the string.
	 */
	result = edj_string("", len);

	/* Loop through the args again, building the result */
	for (s = result->text, scan = args->first; scan; scan = scan->next) { /* undeferred */
		if (scan->type == EDJ_NUMBER) {
			in = wctomb(s, fromCharCodeGetWC(scan));
			if (in > 0)
				s += in;
		} else if (scan->type == EDJ_ARRAY) {
			for (elem = edj_first(scan); elem; elem = edj_next(elem)) {
				in = wctomb(s, fromCharCodeGetWC(elem));
				if (in > 0)
					s += in;
			}
		} else if (scan->type == EDJ_STRING) {
			strcpy(s, scan->text);
			s += strlen(scan->text);
		}
	}

	/* Done! */
	return result;
}

/* Append str to buf, extending buf if necessary.  Return buf */
static char *addstr(char *buf, size_t *refsize, size_t used, const char *str, size_t len)
{
	/* If size is -1 then use strlen() to find it */
	if (len == (size_t)-1)
		len = strlen(str);

	/* If buf is too small, extend it */
	if (used + len + 1 > *refsize) {
		*refsize = ((*refsize + len) | 0xff) + 1;
		buf = realloc(buf, *refsize);
	}

	/* Append the new string, and a trailing '\0' */
	memcpy(buf + used, str, len);
	buf[used + len] = '\0';

	return buf;
}

static edj_t *help_replace(edj_t *args, regex_t *preg, int globally)
{
	const char	*subject, *search, *replace;
	size_t		searchlen;
	int		ignorecase;
	const char	*found;
	char		*buf;
	size_t		bufsize, used;
	regmatch_t	matches[10];
	int		m, scan, chunk, in;
	edj_t		*result;

	/* Check parameters */
	if (args->first->type != EDJ_STRING
	 || args->first->next == NULL /* undeferred */
	 || (!preg && args->first->next->type != EDJ_STRING) /* undeferred */
	 || args->first->next->next == NULL /* undeferred */
	 || args->first->next->next->type != EDJ_STRING) /* undeferred */
		return NULL;

	/* Copy parameter strings into variables */
	subject = args->first->text;
	search = (preg ? NULL : args->first->next->text); /* undeferred */
	replace = args->first->next->next->text; /* undeferred */
	ignorecase = edj_is_true(args->first->next->next->next); /* undeferred */

	/* Start building a replacement string */
	bufsize = 128;
	buf = malloc(bufsize);
	used = 0;
	buf[0] = '\0';

	/* Find the first/next match */
	if (preg) {
		/* REGULAR EXPRESSION VERSION */

		/* For each match... */
		while (0 == regexec(preg, subject, 10, matches, 0)) {
			/* Include any text from before the match */
			buf = addstr(buf, &bufsize, used, subject, matches[0].rm_so);
			used += matches[0].rm_so;

			/* Copy replacement text, handling $n notations */
			for (scan = chunk = 0; replace[scan]; scan++) {
				if (replace[scan] == '$') {
					/* Copy plain text before $ */
					if (scan > chunk) {
						buf = addstr(buf, &bufsize, used, replace + chunk, scan - chunk);
						used += scan - chunk;
					}

					/* Substitute for $n */
					scan++;
					chunk = scan;
					if (replace[scan] == '&')
						m = 0;
					else if (replace[scan] >= '0' && replace[scan] <= '9')
						m = replace[scan] - '0';
					else
						continue;
					chunk++;
					if (matches[m].rm_so >= 0 && matches[m].rm_so < matches[m].rm_eo) {
						buf = addstr(buf, &bufsize, used, subject + matches[m].rm_so, matches[m].rm_eo - matches[m].rm_so);
						used += matches[m].rm_eo - matches[m].rm_so;
					}
				}
			}

			/* Final segment of replacement, after the last $n */
			if (replace[chunk] != '\0') {
				buf = addstr(buf, &bufsize, used, &replace[chunk], -1);
				used += strlen(&replace[chunk]);
			}

			/* Move past this match */
			subject += matches[0].rm_eo;

			/* If that last match was empty, then skip 1 character */
			if (matches[0].rm_eo == matches[0].rm_so && *subject) {
				/* Find the byte-length of the next character */
				wchar_t wc;
				int in = mbtowc(&wc, subject, MB_CUR_MAX);

				/* Move it to the result string buffer */
				buf = addstr(buf, &bufsize, used, subject, (size_t)in);
				used += in;
				subject += in;
			}

			/* If only supposed to do once, break out of the loop */
			if (!globally)
				break;
		}

		/* Append the tail of the subject to the buf */
		buf = addstr(buf, &bufsize, used, subject, -1);

	} else {
		/* STRING VERSION */

		/* For each match...  */
		while ((found = edj_mbs_str(subject, search, NULL, &searchlen, 0, ignorecase)) != NULL) {
			/* Add any text from the subject string before the match */
			if (found != subject) {
				buf = addstr(buf, &bufsize, used, subject, (size_t)(found - subject));
				used += (size_t)(found - subject);
			}

			/* Add the replacement text */
			buf = addstr(buf, &bufsize, used, replace, -1);
			used += strlen(replace);

			/* Move past the match. */
			subject = found + searchlen;
			if (!globally)
				break;

			/* If the match was zero-length, then skip a character */
			if (*subject && searchlen == 0) {
				wchar_t wc;
				in = mbtowc(&wc, subject, MB_CUR_MAX);
				if (in > 0) {
					buf = addstr(buf, &bufsize, used, subject, in);
					subject += in;
				}
			}
		}

		/* Append the tail of the subject to the buf */
		buf = addstr(buf, &bufsize, used, subject, -1);
	}

	/* Copy the string into an edj_t, and return it */
	result = edj_string(buf, -1);

	/* Clean up */
	free(buf);

	return result;
}

/* Replace the first instance of a substring or regular expression */
static edj_t *jfn_replace(edj_t *args, void *agdata)
{
	edjfuncextra_t *recon = (edjfuncextra_t *)agdata;
	edjcalc_t *regex = recon->regex;
	if (regex)
		return help_replace(args, regex->u.regex.preg, regex->u.regex.global);
	else
		return help_replace(args, NULL, 0);
}

/* Replace all instances of a substring or regular expression */
static edj_t *jfn_replaceAll(edj_t *args, void *agdata)
{
	edjfuncextra_t *recon = (edjfuncextra_t *)agdata;
	edjcalc_t *regex = recon->regex;
	if (regex)
		return help_replace(args, regex->u.regex.preg, 1);
	else
		return help_replace(args, NULL, 10);
}

static edj_t *help_match(edj_t *args, regex_t *preg, int globally)
{
	const char	*subject, *search;
	size_t		searchlen;
	int		ignorecase;
	const char	*found;
	regmatch_t	matches[10];
	int		in;
	edj_t		*result;

	/* Check parameters */
	if (args->first->type != EDJ_STRING
	 || args->first->next == NULL /* undeferred */
	 || (!preg && args->first->next->type != EDJ_STRING)) /* undeferred */
		return NULL;

	/* Copy parameter strings into variables */
	subject = args->first->text;
	search = (preg ? NULL : args->first->next->text); /* undeferred */
	ignorecase = edj_is_true(args->first->next->next); /* undeferred */

	/* Start building the result array */
	result = edj_array();

	/* Find the first/next match */
	if (preg) {
		/* REGULAR EXPRESSION VERSION */

		/* For each match... */
		while (0 == regexec(preg, subject, 10, matches, 0)) {
			/* Append the match to the result list.  If not doing
			 * it globally then also append and subexpression
			 * matches 
			 */
			edj_append(result, edj_string(subject + matches[0].rm_so, matches[0].rm_eo - matches[0].rm_so));
			if (!globally) {
				for (in = 1; in < 10 && matches[in].rm_so >= 0; in++)
					edj_append(result, edj_string(subject + matches[in].rm_so, matches[in].rm_eo - matches[in].rm_so));

			}

			/* Move past this match */
			subject += matches[0].rm_eo;

			/* If that last match was empty, then skip 1 character */
			if (matches[0].rm_eo == matches[0].rm_so && *subject) {
				/* Find the byte-length of the next character */
				wchar_t wc;
				int in = mbtowc(&wc, subject, MB_CUR_MAX);
				if (in > 0)
					subject += in;
			}

			/* If only supposed to do once, break out of the loop */
			if (!globally)
				break;
		}

	} else {
		/* STRING VERSION */

		/* For each match...  */
		while ((found = edj_mbs_str(subject, search, NULL, &searchlen, 0, ignorecase)) != NULL) {
			edj_append(result, edj_string(found, searchlen));

			/* Move past the match. */
			subject = found + searchlen;
			if (!globally)
				break;

			/* If the match was zero-length, then skip a character */
			if (*subject && searchlen == 0) {
				wchar_t wc;
				in = mbtowc(&wc, subject, MB_CUR_MAX);
				if (in > 0)
					subject += in;
			}
		}
	}

	/* If no matches found, return null */
	if (!result->first) {
		edj_free(result);
		result = edj_null();
	}

	return result;
}

/* Replace the first instance of a substring or regular expression */
static edj_t *jfn_match(edj_t *args, void *agdata)
{
	edjfuncextra_t *recon = (edjfuncextra_t *)agdata;
	edjcalc_t *regex = recon->regex;
	if (regex)
		return help_match(args, regex->u.regex.preg, regex->u.regex.global);
	else
		return help_match(args, NULL, 0);
}

/* Replace all instances of a substring or regular expression */
static edj_t *jfn_matchAll(edj_t *args, void *agdata)
{
	edjfuncextra_t *recon = (edjfuncextra_t *)agdata;
	edjcalc_t *regex = recon->regex;
	if (regex)
		return help_match(args, regex->u.regex.preg, 1);
	else
		return help_match(args, NULL, 10);
}

/* This is a helper function for indexOf(), lastIndexOf(), and includes().
 * These three are similar enough to benefit from common code.  Returns -2 or
 * -3 on bad parameters, -1 if not found, or an index number otherwise.
 */
int help_indexOf(edj_t *args, int last)
{
	int	ignorecase;

	/* We need at least 2 arguments.  Third may be ignorecase flag */
	if (!args->first->next) /* undeferred */
		return -2;
	ignorecase = edj_is_true(args->first->next->next); /* undeferred */
	if (ignorecase && args->first->next->type != EDJ_STRING) /* undeferred */
		return -3;

	/* Array version?  String version? */
	if (args->first->type == EDJ_ARRAY) {
		/* Array version! */
		edj_t	*haystack = args->first;
		edj_t	*needle = args->first->next;; /* undeferred */
		edj_t	*scan;
		int	i, found;

		if (last) {
			/* Scan the entire array.  Remember the index of the
			 * most recent match.
			 */
			found = -1;
			for (i = 0, scan = edj_first(haystack); scan; i++, scan = edj_next(scan)) {
				if (ignorecase) {
					/* Case-insensitive search for a string */
					if (scan->type == EDJ_STRING && edj_mbs_casecmp(scan->text, needle->text) == 0)
						found = i;
				} else {
					/* Search for anything, case-sensitive */
					if (edj_equal(scan, needle))
						found = i;
				}
			}

			/* Return the last match */
			if (found != -1)
				return found;
		} else {
			/* Scan the array forward.  Much better! */
			for (i = 0, scan = edj_first(haystack); scan; i++, scan = edj_next(scan)) {

				if (ignorecase) {
					/* Case-insensitive search for a string */
					if (scan->type == EDJ_STRING && edj_mbs_casecmp(scan->text, needle->text) == 0) {
						edj_break(scan);
						return i;
					}
				} else {
					/* Search for anything, case-sensitive */
					if (edj_equal(scan, needle)) {
						edj_break(scan);
						return i;
					}
				}
			}
		}
	} else if (args->first->type == EDJ_STRING) {
		/* String version! */

		char *haystack = args->first->text;
		char *needle = args->first->next->text; /* undeferred */
		size_t	position;

		if (edj_mbs_str(haystack, needle, &position, NULL, last, ignorecase))
			return (int)position;

	} else {
		/* Trying to search in something other than an array or string */
		return -2;
	}

	/* If we get here, we didn't find it */
	return -1;
}

/* Return a boolean indicator of whether array or string contains target */
static edj_t *jfn_includes(edj_t *args, void *agdata)
{
	int	i = help_indexOf(args, 0);
	if (i == -2)
		return edj_error_null(NULL, "srch:The %s function requires an array or string, and something to search for", "includes");
	if (i == -3)
		return edj_error_null(NULL, "srchIC:The %s function's ignorecase flag only works when searching for a string", "includes");
	return edj_boolean(i >= 0);
}

/* Return a number indicating the position of the first match within an array
 * or string, or -1 if no match is found.
 */
static edj_t *jfn_indexOf(edj_t *args, void *agdata)
{
	int	i = help_indexOf(args, 0);
	if (i == -2)
		return edj_error_null(NULL, "srch:The %s function requires an array or string, and something to search for", "indexOf");
	if (i == -3)
		return edj_error_null(NULL, "srchIC:The %s function's ignorecase flag only works when searching for a string", "indexOf");
	return edj_from_int(i);
}

/* Return a number indicating the position of the last match within an array
 * or string, or -1 if no match is found.
 */
static edj_t *jfn_lastIndexOf(edj_t *args, void *agdata)
{
	int	i = help_indexOf(args, 1);
	if (i == -2)
		return edj_error_null(NULL, "srch:The %s function requires an array or string, and something to search for", "lastIndexOf");
	if (i == -3)
		return edj_error_null(NULL, "srchIC:The %s function's ignorecase flag only works when searching for a string", "lastIndexOf");
	return edj_from_int(i);
}

/* Return a boolean indicator of whether a string begins with a target */
static edj_t *jfn_startsWith(edj_t *args, void *agdata)
{
	size_t	len;
	char	*haystack, *needle;

	/* Requires two strings */
	if (args->first->type != EDJ_STRING
	 || !args->first->next /* undeferred */
	 || args->first->next->type != EDJ_STRING) { /* undeferred */
		return edj_error_null(NULL, "startsEndsWith:The %s function requires two strings", "startsWith");
	}
	haystack = args->first->text;
	needle = args->first->next->text; /* undeferred */

	/* Compare the leading part of the first string to the second */
	if (edj_is_true(args->first->next->next)) { /* undeferred */
		/* Case-insensitive version */
		len = edj_mbs_len(needle);
		return edj_boolean(edj_mbs_ncasecmp(haystack, needle, len) == 0);
	} else {
		/* Case-sensitive version */
		len = strlen(needle);
		return edj_boolean(strncmp(haystack, needle, len) == 0);
	}
}

/* Return a boolean indicator of whether a string ends with a target */
static edj_t *jfn_endsWith(edj_t *args, void *agdata)
{
	size_t	haylen, len;
	const char	*haystack, *needle;

	/* Requires two strings */
	if (args->first->type != EDJ_STRING
	 || !args->first->next /* undeferred */
	 || args->first->next->type != EDJ_STRING) { /* undeferred */
		return edj_error_null(NULL, "startsEndsWith:The %s function requires two strings", "endsWith");
	}
	haystack = args->first->text;
	needle = args->first->next->text; /* undeferred */

	/* Compare the leading part of the first string to the second */
	if (edj_is_true(args->first->next->next)) { /* undeferred */
		/* Case-insensitive version */
		haylen = edj_mbs_len(haystack);
		len = edj_mbs_len(needle);
		if (len > haylen)
			return edj_boolean(0);
		haystack = edj_mbs_substr(haystack, haylen - len, NULL);
		return edj_boolean(edj_mbs_casecmp(haystack, needle) == 0);
	} else {
		/* Case-sensitive version */
		haylen = strlen(haystack);
		len = strlen(needle);
		if (len > haylen)
			return edj_boolean(0);
		haystack += haylen - len;
		return edj_boolean(strcmp(haystack, needle) == 0);
	}
}


/* Split a string into an array of substrings */
static edj_t *jfn_split(edj_t *args, void *agdata)
{
	edjfuncextra_t *recon = (edjfuncextra_t *)agdata;
	char	*str, *next;
	edj_t	*djson;		/* delimiter, as an edj_t */
	char	*delim;		/* delimiter if djson is a EDJ_STRING */
	size_t	delimlen;
	regex_t *regex;
	regmatch_t matches[10];
	int	nelems, limit, all, regexmatch;
	edj_t	*result;
	wchar_t	wc;	/* found multibyte char */
	int	len;	/* length in bytes of a multibyte char */
	int	i;

	/* Check parameters */
	if (args->first->type != EDJ_STRING)
		return edj_error_null(NULL, "splitStr:%s() requires a string as its first parameter", "split");
	str = args->first->text;
	djson = args->first->next; /* undeferred */
	if (!djson || (edj_is_null(djson) && (!recon->regex || !(recon->regex->u.regex.preg)))) {
		/* If no delimiter (not even a regex) then return the string
		 * as the only member of an array.
		 */
		result = edj_array();
		edj_append(result, edj_string(args->first->text, -1));
		return result;
	}
	regex = NULL;
	delim = NULL;
	if (edj_is_null(djson) && agdata && ((edjcalc_t *)agdata)->u.regex.preg)
		regex = recon->regex->u.regex.preg;
	else {
		if (djson->type != EDJ_STRING)
			return edj_error_null(NULL, "splitDelim:%s() delimiter must be a string or regex", "split");
		delim = djson->text;
		delimlen = strlen(delim); /* yes, byte length not char count */
	}
	if (!djson->next) /* undeferred */
		limit = 0;
	else if (djson->next->type != EDJ_NUMBER) /* undeferred */
		return edj_error_null(NULL, "splitLimit:%s() third parameter should be a number", "split");
	else
		limit = edj_int(djson->next); /* undeferred */
	all = 0;
	if (limit < 0) {
		all = 1;
		limit = -limit;
	}
	/* AT THIS POINT...
	 * str is the string to be split
	 * delim is NULL or the delimiter string, maybe "" for character split
	 * delimlen is the byte length of delim, if delim is not NULL.
	 * regex is NULL or the delimiter regex
	 * limit is max array size, or 0 for unlimited
	 * all is 1 if last element should contain all remaining text, 0 to clip
	 */

	/* Start the result array */
	result = edj_array();

	/* Append substrings to the array until we hit limit.  If the last
	 * response element is intended to include all remaining text, then
	 * we want to end 1 step before the limit, so we can do that last
	 * one specially.
	 */
	len = 1;
	regexmatch = 0;
	for (nelems = 0; (*str || len > 0) && (limit == 0 || nelems < limit - all); str = next) {
		/* Find the next delimiter as char, string, or regex */
		if (delim && !*delim) {
			/* Find the byte length of the next char */
			len = mbtowc(&wc, str, MB_CUR_MAX);

			/* Next substring will start at next char */
			next = str + len;
		} else if (delim) {
			/* Scan for the next match */
			for (len = 0; str[len] && strncmp(&str[len], delim, delimlen); len++)
			{
			}

			/* If we hit the end of the string without finding
			 * a match, then "next" should be the end of str.
			 * If there was a match, then next is after delim.
			 */
			if (!str[len])
				next = &str[len];
			else
				next = &str[len] + delimlen;
		} else /* regex */ {
			/* Search for the next match */
			regexmatch = (0 == regexec(regex, str, 10, matches, 0));

			if (regexmatch) {
				/* Found! matches[0] contains overall match */
				len = matches[0].rm_so;
				next = &str[matches[0].rm_eo];

				/* If the regex matched an empty string, then
				 * advance by one extra character.  Otherwise
				 * we'd get stuck in an infinite loop on the
				 * same match.
				 */
				if (matches[0].rm_so == matches[0].rm_eo && *next)
					next++;
			} else {
				len = strlen(str);
				next = str + len;
			}
		}

		/* AT THIS POINT...
		 * str is the start of the next segment
		 * len is the length in bytes of the next segment
		 * next is the start of the next segment
		 */

		/* Add the next segment to the array */
		edj_append(result, edj_string(str, len));
		nelems++;

		/* If we're using regexp, there may be subexpressions too */
		if (regex && regexmatch) {
			char *tail = next;
			for (i = 1; (limit == 0 || nelems < limit - all) && i <= 9; i++) {
				if (matches[i].rm_so >= 0) {
					edj_append(result, edj_string(str + matches[i].rm_so, matches[i].rm_eo - matches[i].rm_so));
					nelems++;
					tail = &str[matches[i].rm_eo];
				}
			}

			/* If we hit the limit, then set next to tail. That way,
			 * if "all" is in effect, everything after the last
			 * subexpression will be included in the last element.
			 */
			if (limit > 0 && nelems >= limit - all) {
				next = tail;
				len = 0;
			}
		}

		/* If we hit the end, set len to 0 */
		if (!*next)
			len = 0;
	}

	/* If we hit the limit and are doing "all", then copy everything left
	 * into one final element.
	 */
	if (all && nelems >= limit - all)
		edj_append(result, edj_string(str, -1));

	/* Return it! */
	return result;
}



/* Fetch an environment variable */
static edj_t *jfn_getenv(edj_t *args, void *agdata)
{
	char	*value;

	/* If not given a string parameter, then fail */
	if (!args->first || args->first->type != EDJ_STRING || args->first->next) /* undeferred */
		return edj_error_null(NULL, "string:%s() expects a string parameter", "getenv");

	/* Fetch the value of the environment variable.  If no such variable
	 * exists, then get NULL.
	 */
	value = getenv(args->first->text);
	if (!value)
		return edj_null();
	return edj_string(value, -1);
}

/* Convert data to a JSON string */
static edj_t *jfn_stringify(edj_t *args, void *agdata)
{
	char	*str;
	edj_t	*result;

	/* If there are two args and the first is an empty object, then skip it
	 * on the assumption that it is the JSON object. Convert the second
	 * argument instead.
	 */
	edj_t *data = args->first;
	if (data->next && data->type == EDJ_OBJECT) /* undeferred */
		data = data->next; /* undeferred */

	/* Convert to string */
	str = edj_serialize(data, NULL);

	/* Stuff the string into an edj_t and return it */
	result = edj_string(str, -1);
	free(str);
	return result;
}

/* Convert JSON string to data */
static edj_t *jfn_parse(edj_t *args, void *agdata)
{
	/* If there are two args and the first is an empty object, then skip it
	 * on the assumption that it is the JSON object. Convert the second
	 * argument instead.
	 */
	edj_t *data = args->first;
	if (data->next && data->type == EDJ_OBJECT) /* undeferred */
		data = data->next; /* undeferred */

	/* We can only parse strings */
	if (data->type != EDJ_STRING)
		return edj_error_null(NULL, "string:%s() only works on strings", "parse");

	/* Parse it */
	return edj_parse_string(data->text);
}

/* Convert a string to an integer */
static edj_t *jfn_parseInt(edj_t *args, void *agdata)
{
	int	value;
	if (args->first->type == EDJ_STRING
	 || (args->first->type == EDJ_NUMBER && args->first->text[0])) {
		char	*digits = args->first->text;
		if (*digits == '0') {
			int	radix;
			switch (digits[1]) {
			case 'x': case 'X': radix = 16;	digits += 2; break;
			case 'o': case 'O': radix = 8;	digits += 2; break;
			case 'b': case 'B': radix = 2;	digits += 2; break;
			default:	    radix = 8;
			}
			value = (int)strtol(digits, NULL, radix);
		} else
			value = atoi(digits);
	} else if (args->first->type == EDJ_NUMBER && args->first->text[1] == 'i')
		value = EDJ_INT(args->first);
	else if (args->first->type == EDJ_NUMBER /* text[1] == 'f' */)
		value = (int)EDJ_DOUBLE(args->first);
	else
		return edj_error_null(NULL, "string:%s() expects a string", "parseInt");

	return edj_from_int(value);
}

/* Convert a string to a floating point number */
static edj_t *jfn_parseFloat(edj_t *args, void *agdata)
{
	double	value;
	if (args->first->type == EDJ_STRING
	 || (args->first->type == EDJ_NUMBER && args->first->text[0]))
		value = atof(args->first->text);
	else if (args->first->type == EDJ_NUMBER && args->first->text[1] == 'i')
		value = (double)EDJ_INT(args->first);
	else if (args->first->type == EDJ_NUMBER /* text[1] == 'f' */)
		value = EDJ_DOUBLE(args->first);
	else
		return edj_error_null(NULL, "string:%s() expects a string", "parseFloat");
	return edj_from_double(value);
}


/* This implements the shared logic for find() and grep () */
static edj_t *find_or_grep(edj_t *args, void *agdata, int grep, char **refDefaultTable)
{
	edjfuncextra_t *recon = (edjfuncextra_t *)agdata;
	regex_t *regex = recon->regex ? recon->regex->u.regex.preg : NULL;
	edj_t	*haystack, *needle, *other;
	char	*defaulttable, *needkey;
	int	ignorecase;

	/* If first parameter is an object or array, that's the haystack;
	 * otherwise use the default table.
	 */
	if (args->first->type == EDJ_OBJECT || args->first->type == EDJ_ARRAY) {
		haystack = args->first;
		needle = args->first->next; /* undeferred */
		defaulttable = NULL;
	} else {
		haystack = edj_context_default_table(recon->context, &defaulttable);
		if (!haystack)
			return edj_error_null(NULL, "noDefTable:No default table");
		needle = args->first;
	}
	if (!needle)
		return edj_error_null(NULL, "find:%s() needs to know what to search for", grep ? "grep" : "find");

	/* Check for optional args after "needle" */
	ignorecase = 0;
	needkey = NULL;
	for (other = needle->next; other; other = other->next) { /* undeferred */
		if (other->type == EDJ_BOOLEAN)
			ignorecase = edj_is_true(other);
		else if (other->type == EDJ_STRING && !needkey)
			needkey = other->text;
		else {
			return edj_error_null(NULL, "findArg:%s() was passed an unexpected extra parameter", grep ? "grep" : "find");
		}
	}

	/* If the caller cares about whether we're using the default table,
	 * then return that too via the refDefaultTable arg.
	 */
	if (refDefaultTable)
		*refDefaultTable = defaulttable;
	else if (defaulttable)
		free(defaulttable);

	/* Search! */
	if (grep) {
		if (regex)
			return edj_grep_regex(haystack, regex, needkey);
		else if (edj_is_null(needle))
			return edj_grep(haystack, NULL, 0, needkey);
		else
			return edj_grep(haystack, needle, ignorecase, needkey);
	} else {
		if (regex)
			return edj_find_regex(haystack, regex, needkey);
		else if (edj_is_null(needle))
			return edj_find(haystack, NULL, 0, needkey);
		else
			return edj_find(haystack, needle, ignorecase, needkey);
	}

}

/* Do a deep search for a given value */
static edj_t *jfn_find(edj_t *args, void *agdata)
{
	edj_t	*result;
	char	*defaulttable = NULL;

	result = find_or_grep(args, agdata, 0, &defaulttable);

	/* If we were searching through the default table, then prepend its
	 * expression to the "expr" members of the results.  Note that since
	 * the default table is always an array, "expr" currently begins with
	 * a subscript, not a member name, so we don't need to add a "."
	 * between them.
	 */
	if (result->type == EDJ_ARRAY && defaulttable) {
		edj_t	*scan;
		char *buf = NULL;
		char *expr;
		size_t	bufsize = 0;
		size_t	dtlen = strlen(defaulttable);
		size_t	totlen;
		for (scan = edj_first(result); scan; scan = edj_next(scan)) {
			expr = edj_text_by_key(scan, "expr");
			assert(expr && *expr == '[');
			totlen = dtlen + strlen(expr);
			if (!buf || totlen + 1 > bufsize) {
				if (buf)
					free(buf);
				bufsize = (totlen | 0x1f) + 1;
				buf = malloc(bufsize);
			}
			strcpy(buf, defaulttable);
			strcat(buf, expr);
			edj_append(scan, edj_key("expr", edj_string(buf, -1)));
		}
		if (buf)
			free(buf);

	}

	/* If we have a string describing the default table, free it now */
	if (defaulttable)
		free(defaulttable);

	/* Return the result */
	return result;
}


/* Find rows containing a given value. */
static edj_t *jfn_grep(edj_t *args, void *agdata)
{
	edj_t	*result;

	result = find_or_grep(args, agdata, 1, NULL);

	/* Return the result */
	return result;
}


static edj_t *jfn_hash(edj_t *args, void *agdata)
{
	int	hash = 0;

	if (args->first->next) {
		if (args->first->next->type != EDJ_NUMBER || args->first->next->next)
			return edj_error_null(NULL, "badargs:Bad arguments passed to %s()", "hash");
		hash = edj_int(args->first->next);
	}
	return edj_from_int(edj_hash(args->first, hash));
}

static edj_t *jfn_diff(edj_t *args, void *agdata)
{
	edjfuncextra_t *recon = (edjfuncextra_t *)agdata;
	edj_t	*oldjx, *newjx;
	char	*defaulttable;
	edjdiffstyle_t style;

	/* Check the arguments.  We could be passed two items to diff, or one
	 * to diff against the default table.  We can also be passed a number
	 * to treat as the diff style, defaulting to the "diffstyle" config
	 * setting.
	 */
	style = edj_config_get_int(NULL, "diffstyle");
	if (args->first->next && args->first->next->type != EDJ_NUMBER) {
		/* Two things to diff, maybe with a style after that */
		oldjx = args->first;
		newjx = args->first->next;
		if (args->first->next->next && args->first->next->next->type == EDJ_NUMBER)
			style = (edjdiffstyle_t)edj_int(args->first->next->next);
	} else {
		/* One thing to compare to the default table */
		oldjx = edj_context_default_table(recon->context, &defaulttable);
		newjx = args->first;
		if (args->first->next && args->first->next->type == EDJ_NUMBER)
			style = (edjdiffstyle_t)edj_int(args->first->next);
	}
	return edj_diff(oldjx, newjx, style);
}

static edj_t *jfn_common(edj_t *args, void *agdata)
{
	int	ncols;
	const char **keys;
	edj_t	**columns;
	int	style;
	edj_t	*arg, *mem;
	const char *anon[] = {"A","B","C","D","E","F","G","H","I","J",NULL};
	int	anonCounter;
	edj_t	*result;

	/* Count columns.  They could be members of an object, or anonymous
	 * arrays.
	 */
	style = edj_config_get_int("common", "style");
	for (ncols = 0, arg = args->first; arg; arg = arg->next) { /* undeferred */
		if (arg->type == EDJ_NUMBER)
			style = edj_int(arg);
		else if (arg->type == EDJ_ARRAY)
			ncols++;
		else if (arg->type == EDJ_OBJECT) {
			for (mem = arg->first; mem; mem = mem->next) {
				if (mem->first->type == EDJ_ARRAY)
					ncols++;
			}
		}
	}

	/* Collect the names and data for each column */
	keys = calloc(ncols + 1, sizeof(char *));
	columns = calloc(ncols + 1, sizeof(edj_t *));
	anonCounter = 0;
	for (ncols = 0, arg = args->first; arg; arg = arg->next) { /* undeferred */
		if (arg->type == EDJ_NUMBER)
			; /* Already handled */
		else if (arg->type == EDJ_ARRAY) {
			if ((style & EDJ_COMMON_FORCE) == 0 && edj_is_table(arg))
				goto ShouldNotBeTable;
			keys[ncols] = anon[anonCounter++];
			if (keys[ncols] == NULL)
				goto TooManyAnons;
			columns[ncols] = arg;
			ncols++;
		} else if (arg->type == EDJ_OBJECT) {
			for (mem = arg->first; mem; mem = mem->next) {
				if (mem->first->type == EDJ_ARRAY) {
					if ((style & EDJ_COMMON_FORCE) == 0 && edj_is_table(arg))
						goto ShouldNotBeTable;
					keys[ncols] = mem->text;
					columns[ncols] = mem->first;
					ncols++;
				}
			}
		} else
			goto BadArgs;
	}

	/* Generate the result table */
	result = edj_common(keys, columns, style);
	free(keys);
	free(columns);
	return result;

ShouldNotBeTable:
	free(keys);
	free(columns);
	return edj_error_null(NULL, "noTable:The %s() function doesn't like tables", "common");

TooManyAnons:
	free(keys);
	free(columns);
	return edj_error_null(NULL, "tooManyAnons:The %s() function can't handle that many anonymous arrays.", "common");

BadArgs:
	free(keys);
	free(columns);
	return edj_error_null(NULL, "badArgs:The %s() accepts arrays, objects of arrays, and maybe a style number.", "common");
}


static edj_t *jfn_blob(edj_t *args, void *agdata)
{
	edj_t *in = args->first;
	edj_t *scan;
	edjblobconv_t conv, conv2;
	int	i;

	/* scan for additional arguments */
	conv = conv2 = 0; /* impossible value */
	for (scan = args->first->next; scan; scan = scan->next){/* undeferred */
		if (scan->type == EDJ_NUMBER) {
			i = edj_int(scan);
			if (i >= EDJ_BLOB_BYTES && i <= EDJ_BLOB_ANY) {
				if (conv)
					conv2 = edj_int(scan);
				else
					conv = edj_int(scan);
			} else
				return edj_error_null(NULL, "blobNumber:Bad number passed to the %s() function", "blob");
		} else
			return edj_error_null(NULL, "arg:Bad argument passed to the %s() function", "blob");
	}

	/* conv describes the output, and defaults to EDJ_BLOB_BYTES unless
	 * the input is an array, in which case it defaults to EDJ_BLOB_STRING.
	 */
	if (!conv)
		conv = in->type == EDJ_STRING ? EDJ_BLOB_BYTES : EDJ_BLOB_STRING;

	/* conv2 describes the input.  It is ignored unless the input is a
	 * string, and it defaults to EDJ_BLOB_UTF8.
	 */
	if (!conv2)
		conv2 = EDJ_BLOB_UTF8;

	/* Do it.  The real guts are in blob.c */
	return edj_blob(in, conv, conv2);
}

/******************************************************************************/
/* Date/time functions. The real guts are in datetime.c */


/* Return an ISO date string */
static edj_t *jfn_date(edj_t *args, void *agdata)
{
	return edj_datetime_fn(args, "date");
}

/* Return an ISO time string, possibly tweaking the time zone */
static edj_t *jfn_time(edj_t *args, void *agdata)
{
	return edj_datetime_fn(args, "time");
}

/* Return an ISO dateTime string, possibly tweaking the time zone */
static edj_t *jfn_dateTime(edj_t *args, void *agdata)
{
	return edj_datetime_fn(args, "datetime");
}

/* Convert ISO period between string and number. */
static edj_t *jfn_period(edj_t *args, void *agdata)
{
	return edj_datetime_fn(args, "period");
}

/******************************************************************************/
/* Locale-specific money formatting */

static edj_t *jfn_money(edj_t *args, void *agdata)
{
	char	*format, *scan;
	double	money;
	char	buf[100];
	int	nconv, neg, digits;
	struct lconv *lconv;
	size_t	decimal_len, neg_len;

	/* Check arguments */
	if (args->first->type == EDJ_NUMBER) {
		/* Converting a number to a string */
		money = edj_double(args->first);
		if (!args->first->next)
			format = "%n";
		else if (args->first->next->type == EDJ_STRING && !args->first->next->next)
			format = args->first->next->text;
		else
			return edj_error_null(NULL, "moneyArgs:The only extra argument is an optional format string");

		/* Make sure the format has only a single % conversion specifier */
		for (scan = format, nconv = 0; *scan; scan++) {
			if (*scan == '%') {
				if (scan[1] == '%')
					scan++;
				else
					nconv++;
			}
		}
		if (nconv != 1) {
			return edj_error_null(NULL, "moneyFmt:The format string must have exactly one %%n or %%i conversion specifier");
		}

		/* Do the conversion */
		if (strfmon(buf, sizeof buf, format, money) < 0) {
			return edj_error_null(NULL, "moneyLen:Conversion failed due to length");
		}

		/* Return it */
		return edj_string(buf, -1);

	} else if (args->first->type == EDJ_STRING && !args->first->next) {
		/* Converting a string to a number */

		/* Copy digits, sign, and decimal point to buf */
		lconv = localeconv();
		decimal_len = strlen(lconv->mon_decimal_point);
		neg_len = strlen(lconv->negative_sign);
		nconv = 0;
		buf[nconv++] = '-';
		neg = digits = 0;
		for (scan = args->first->text; *scan; scan++) {
			/* Guard against overflow */
			if (nconv >= sizeof buf - 1)
				return edj_error_null(NULL, "moneyUnfmt:String too long to convert");

			/* Copy digits and decimal point.  Also watch for negative sign */
			if (!strncmp(scan, lconv->mon_decimal_point, decimal_len)) {
				buf[nconv++] = '.';
				scan += decimal_len - 1;
			} else if (!strncmp(scan, lconv->negative_sign, neg_len)) {
				neg = 1;
				scan += neg_len - 1;
			} else if (*scan == '(') {
				neg = 1;
			} else if (*scan >= '0' && *scan <= '9') {
				buf[nconv++] = *scan;
				digits++;
			}
		}
		buf[nconv] = '\0';
		if (digits == 0)
			edj_error_null(NULL, "moneyEmpty:The string doesn't contain any digits");

		/* Convert to binary */
		if (neg)
			money = atof(buf);
		else
			money = atof(buf + 1);

		/* Return it */
		return edj_from_double(money);

	}

	/* Args don't make sense */
	return edj_error_null(NULL, "money:Bad arguments to %s()", "money");
}

/******************************************************************************/
/* Math functions.  For the sake of JavaScript compatibility, the first
 * argument to these may optionally be the "Math" object, which is ignored.
 */

static edj_t *jfn_abs(edj_t *args, void *agdata)
{
	double d;

	/* Get the number, skipping an optional "Math" argument */
	edj_t	*num = args->first;
	if (num->type == EDJ_OBJECT)
		num = num->next; /* undeferred */

	/* Arg may be a period string */
	if (num && edj_is_period(num)) {
		edj_t *result = edj_string("", 40); /* enough for any period */
		edj_period_abs(result->text, num->text);
		return result;
	}

	/* Fail if not a number */
	if (!num || num->type != EDJ_NUMBER)
		return edj_error_null(NULL, "number:The %s() function expects a number or period", "abs");

	/* Apply the function */
	d = edj_double(num);
	if (d < 0)
		d = -d;

	/* Return the result */
	return edj_from_double(d);
}

/* Random number */
static edj_t *jfn_random(edj_t *args, void *agdata)
{
	/* Look for an optional limit, after an optional "Math" argument */
	int	limit;
	edj_t	*num = args->first;
	if (num->type == EDJ_OBJECT)
		num = num->next; /* undeferred */
	if (num && num->type == EDJ_NUMBER && (limit = edj_int(num)) >= 2) {
		/* Return an int in the range [0,limit-1] */
		return edj_from_int((int)lrand48() % limit);
	} else {
		/* Return a double in the range [0.0,1.0) */
		return edj_from_double(drand48());
	}
}

/* Sign */
static edj_t *jfn_sign(edj_t *args, void *agdata)
{
	double d;
	int	sign;

	/* Get the number, skipping an optional "Math" argument */
	edj_t	*num = args->first;
	if (num->type == EDJ_OBJECT)
		num = num->next; /* undeferred */

	/* Fail if not a number */
	if (num->type != EDJ_NUMBER)
		return edj_error_null(NULL, "number:The %s() function expects a number", "sign");

	/* Apply the function */
	d = edj_double(num);
	if (d < 0)
		sign = -1;
	else if (d > 0)
		sign = 1;
	else	
		sign = 0;

	/* Return the result */
	return edj_from_int(sign);
}


static edj_t *jfn_wrap(edj_t *args, void *agdata)
{
	char	*str;
	int	width;
	size_t	len;
	edj_t	*result;

	/* Check args */
	if (args->first->type != EDJ_STRING)
		return edj_error_null(NULL, "wrapStr:The %s() function's first argument should be a string to wrap", "wrap");
	str = args->first->text;
	if (args->first->next && args->first->next->type != EDJ_NUMBER) /* undeferred */
		return edj_error_null(NULL, "wrapWidth:The %s() function's second argument should be wrap width", "wrap");
	if (args->first->next) /* undeferred */
		width = edj_int(args->first->next); /* undeferred */
	else
		width = 0;

	/* Passing width=0 uses the default width */
	if (width == 0)
		width = 80; /* !!! should probably be a setting */

	/* Positive means word wrap, negative means character wrap */
	if (width < 0)
		len = edj_mbs_wrap_char(NULL, str, -width);
	else
		len = edj_mbs_wrap_word(NULL, str, width);
	result = edj_string("", len);
	if (width < 0)
		(void)edj_mbs_wrap_char(result->text, str, -width);
	else
		(void)edj_mbs_wrap_word(result->text, str, width);
	return result;
}

/* Helper function for jfn_gap() -- this adds an entry to the result */
static void addgap(edj_t *result, int i, edj_t *prevcopy, edj_t *scan)
{
	edj_t	*row = edj_object();
	edj_append(row, edj_key("index", edj_from_int(i)));
	edj_append(row, edj_key("previous", prevcopy));
	edj_append(row, edj_key("next", edj_copy(scan)));
	edj_append(result, row);
}

static edj_t *jfn_gap(edj_t *args, void *agdata)
{
	edj_t *arr, *scan, *result, *prevcopy;
	time_t	mingap, scanthis, scanprev;
	int	i;
	enum { GAP_NUMBER, GAP_DATE, GAP_TIME, GAP_DATETIME } gaptype;

	/* Get the array to scan */
	arr = args->first;
	if (arr->type != EDJ_ARRAY)
		return edj_error_null(NULL, "gaparray:The %s() function must be passed an array", "gap");

	/* Defend against empty array */
	if (!arr->first)
		return edj_array(); /* empty in, empty out */

	/* Check the data type of the array elements */
	if (arr->first->type == EDJ_NUMBER)
		gaptype = GAP_NUMBER;
	else if (edj_is_date(arr->first))
		gaptype = GAP_DATE;
	else if (edj_is_time(arr->first))
		gaptype = GAP_TIME;
	else if (edj_is_datetime(arr->first))
		gaptype = GAP_DATETIME;
	else
		return edj_error_null(NULL, "gaptype:The %s() function only works on arrays of numbers, dates, times, or datetimes", "gap");
	for (scan = edj_first(arr); scan; scan = edj_next(scan)) {
		if ((gaptype == GAP_NUMBER && scan->type != EDJ_NUMBER)
		 || (gaptype == GAP_DATE && !edj_is_date(scan))
		 || (gaptype == GAP_TIME && !edj_is_time(scan))
		 || (gaptype == GAP_DATETIME && !edj_is_datetime(scan))) {
			edj_break(scan);
			return edj_error_null(NULL, "gapmix:Mixed types in the array for %s()", "gap");
		}
	}

	/* Get the minimum gap.  If not specified, then use default */
	mingap = 2;
	if (args->first->next) {
		if (args->first->next->type == EDJ_NUMBER) {
			/* Scale the number as appropriate for the array's
			 * data type.  Dates are a bit tricky because we want
			 * to be immune to daylight savings changes.
			 */
			mingap = edj_int(args->first->next);
			switch (gaptype) {
			case GAP_NUMBER:   /* no change */ break;
			case GAP_DATE:	   mingap = mingap * 86400 - 3601; break;
			case GAP_TIME:
			case GAP_DATETIME: mingap *= 60; break;
			}
		} else if (edj_is_period(args->first->next)) {
			/* Sanity check */
			if (gaptype == GAP_NUMBER)
				return edj_error_null(NULL, "gapnumber:You can't specify a minimum gap as a period when scanning numbers");

			/* Convert the period string to a number of seconds,
			 * by simulating a period(str, "s") call.  Yes, I know
			 * this is inefficient but we only do it once.
			 */
			edj_t *oldnext, simargs, simnext;
			simargs.type = EDJ_ARRAY;
			simargs.first = args->first->next;
			oldnext = args->first->next->next;
			simargs.first->next = &simnext;
			simnext.type = EDJ_STRING;
			simnext.next = NULL;
			strcpy(simnext.text, "s");
			result = edj_datetime_fn(&simargs, "period");
			args->first->next->next = oldnext;
			if (edj_is_error(result))
				return result;
			assert(result->type == EDJ_NUMBER);
			mingap = edj_int(result);
			edj_free(result);
		} else
			return edj_error_null(NULL, "gapmin:Minimum gap for %s() must be a number or period", "gap");

	} else {
		switch (gaptype) {
		case GAP_NUMBER:     mingap = 2;	     break;
		case GAP_DATE:	     mingap = 172800 - 3601; break;
		case GAP_TIME:
		case GAP_DATETIME:   mingap = 90;	     break;
		}
	}

	/* Scan for gaps.  One tricky thing here is, since the array could
	 * be a deferred array, we need to keep a copy of the previous item.
	 * Merely remembering a pointer returned by edj_next() isn't good
	 * enough.
	 */
	result = edj_array();
	scan = edj_first(arr);
	prevcopy = edj_copy(scan);
	i = 0;
	switch (gaptype) {
	case GAP_NUMBER:
		scanprev = edj_int(scan);
		while ((scan = edj_next(scan)) != NULL) {
			i++;
			scanthis = edj_int(scan);
			if (scanthis - scanprev >= mingap)
				addgap(result, i, prevcopy, scan);
			else
				edj_free(prevcopy);
			prevcopy = edj_copy(scan);
			scanprev = scanthis;
		}
		break;

	case GAP_DATE:
	case GAP_DATETIME:
		scanprev = edj_datetime_seconds(scan->text);
		while ((scan = edj_next(scan)) != NULL) {
			i++;
			scanthis = edj_datetime_seconds(scan->text);
			if (scanthis - scanprev >= mingap)
				addgap(result, i, prevcopy, scan);
			else
				edj_free(prevcopy);
			prevcopy = edj_copy(scan);
			scanprev = scanthis;
		}
		break;

	case GAP_TIME:
		scanprev = edj_time_seconds(scan->text);
		while ((scan = edj_next(scan)) != NULL) {
			i++;
			scanthis = edj_time_seconds(scan->text);
			if (scanthis - scanprev >= mingap)
				addgap(result, i, prevcopy, scan);
			else
				edj_free(prevcopy);
			prevcopy = edj_copy(scan);
			scanprev = scanthis;
		}
		break;
	}
	edj_free(prevcopy);
	return result;

}


static edj_t *jfn_sleep(edj_t *args, void *agdata)
{
	struct timespec ts;
	double	seconds;

	/* Get the sleep duration */
	if (args->first->type == EDJ_NUMBER) {
		seconds = edj_double(args->first);
	} else if (edj_is_period(args->first)) {
		edj_t *jseconds;
		edj_t p, *oldnext;

		/* Build argument array containing args->first and "s". */
		memset(&p, 0, sizeof p);
		p.type = EDJ_STRING;
		p.text[0] = 's';
		oldnext = args->first->next; /* undeferred */
		args->first->next = &p; /* undeferred */

		/* Pass that into edj_datetime_fn() to get seconds. */
		jseconds = edj_datetime_fn(args, "period");
		if (edj_is_error(jseconds)) {
			args->first->next = oldnext; /* undeferred */
			return jseconds;
		}
		seconds = edj_double(jseconds);

		/* Clean up */
		args->first->next = oldnext; /* undeferred */
		edj_free(jseconds);
	} else {
		return edj_error_null(NULL, "sleep:The %s() function should be passed a number of seconds on an ISO-8601 period string", "sleep");
	}

	/* Sanity check */
	if (seconds < 0.0)
		return edj_error_null(NULL, "sleepSign:The %s() function's sleep time must be positive", "sleep");

	/* Sleep */
	ts.tv_sec = (time_t)seconds;
	ts.tv_nsec = 1000000000 * (seconds - ts.tv_sec);
	nanosleep(&ts, NULL);

	/* Return null */
	return edj_null();
}

/* Write data to a file in JSON format */
static edj_t *jfn_writeJSON(edj_t *args, void *agdata)
{
	edj_t	*data, *nocomma;
	char	*filename;
	edjformat_t tweaked;
	FILE	*fp;

	/* Check the args */
	data = args->first;
	if (!args->first->next || args->first->next->type != EDJ_STRING)
		return edj_error_null(NULL, "needFileName:The %s() function's second parameter must be a file name", "writeJSON");
	filename = args->first->next->text;

	/* Open the file */
	fp = fopen(filename, "w");
	if (!fp)
		return edj_error_null(NULL, "writeFile:Can't open %s for writing", filename);

	/* Tweak the output format */
	tweaked = edj_format_default;
	tweaked.color = 0;
	tweaked.graphic = 0;
	tweaked.pretty = 1;
	tweaked.tab = 2;
	tweaked.oneline = 0;
	tweaked.elem = 0;
	strcpy(tweaked.table, "json");
	tweaked.fp = fp;

	/* Write the data.  Temporarily set ->next to NULL so we don't get
	 * an extra comma on the end.
	 */
	nocomma = data->next;
	data->next = NULL;
	edj_print(data, &tweaked);
	data->next = nocomma;

	/* close the file */
	fclose(fp);

	/* Return null */
	return edj_null();
}

/* Return a version of a domain name with "ftp." trimmed off */
static char *shortdomain(char *domain)
{
	char	*dot;

	/* If less than 2 "." then leave it unchanged */
	dot = strchr(domain, '.');
	if (dot)
		dot = strchr(dot + 1, '.');
	if (!dot)
		return domain;

	/* Skip pass the first "." */
	dot = strchr(domain, '.');
	return dot + 1;
}

/* Extract password info from a ~/.netrc file */
static edj_t *jfn_netrc(edj_t *args, void *agdata)
{
	char *domain, *user;
	char phase;	/* '\0'=mismatch, 'm'achine, 'l'ogin, 'p'assword', 'a'ccount, 'k'eyword */
	edj_t *result, *entry;
	char	word[1000];
	int	len, ch;
	char	*netrc;
	FILE *fp;
	struct stat st;

	/* Check arguments */
	domain = user = NULL;
	if (args->first && args->first->type == EDJ_STRING)
		domain = shortdomain(args->first->text);
	if (args->first->next && (args->first->next->type != EDJ_STRING || args->first->next->next))
		return edj_error_null(NULL, "netrcArgs:The netrc() function may be passed a domain name and user name");
	if (args->first->next)
		user = args->first->next->text;

	/* Generate the name of the .netrc file */
	if ((netrc = getenv("NETRC")) == NULL) {
		/* Fail quietly if $HOME is unset or too long */
		if (getenv("HOME") == NULL)
			return NULL;
		if (snprintf(word, sizeof word, "%s/.netrc", getenv("HOME")) >= sizeof word)
			return NULL;
		netrc = word;
	}

	/* Try to open the file.  Fail silently if we can't. */
	fp = fopen(netrc, "r");
	if (!fp)
		return NULL;

	/* FAIL LOUDLY if the file permissions are dangerous */
	fstat(fileno(fp), &st);
	if (!S_ISREG(st.st_mode))
		return edj_error_null(NULL, "netrcNotFile:The %s file isn't a file", netrc);
	if ((st.st_mode & (S_IRWXG|S_IRWXO)) != 0)
		return edj_error_null(NULL, "netrcInsecure:The %s file is accessible by others", netrc);

	/* Start building the response */
	result = edj_array();
	entry = NULL;
	phase = '\0';
	for (len = 0; (ch = fgetc(fp)) != EOF; ) {
		/* Add this character to the word */
		if (!isspace(ch)) {
			if (len < sizeof(word) - 1)
				word[len++] = ch;
			continue;
		}
		if (len == 0)
			continue;
		word[len] = '\0';
		len = 0;

		/* Process the word */
		if (phase == '\0' || phase == 'k') {
			if (!strcmp(word, "default")) {
				if (entry)
					edj_append(result, entry);
				entry = edj_object();
				phase = 'k';
				continue;
			}

			if (!strcmp(word, "machine")) {
				if (entry)
					edj_append(result, entry);
				entry = NULL;
				phase = 'm';
				continue;
			}
		}
		switch (phase) {
		case '\0':
			continue;
		case 'k':
			if (!strcmp(word, "login") || !strcmp(word, "password") || !strcmp(word, "account"))
				phase = *word;
			continue;
		case 'm':
			assert(entry == NULL);
			if (domain && strcmp(domain, shortdomain(word))) {
				/* wrong domain, skip it */
				phase = '\0';
				continue;
			}
			entry = edj_object();
			edj_append(entry, edj_key("machine", edj_string(word, -1)));
			phase = 'k';
			continue;
		case 'l':
			if (user && strcmp(user, word)) {
				/* wrong user, skip it */
				if (entry) {
					edj_free(entry);
					entry = NULL;
				}
				phase = '\0';
				continue;
			}
			edj_append(entry, edj_key("login", edj_string(word, -1)));
			phase = 'k';
			continue;

		case 'p':
			edj_append(entry, edj_key("password", edj_string(word, -1)));
			phase = 'k';
			continue;

		case 'a':
			edj_append(entry, edj_key("account", edj_string(word, -1)));
			phase = 'k';
			continue;
		}
	}
	fclose(fp);

	/* Add the final entry, unless empty */
	if (entry) {
		if (entry->first)
			edj_append(result, entry);
		else
			edj_free(entry);
	}

	/* Return the result */
	return result;
}

/* Manipulate ".key" to hide/show members */
static edj_t *jfn_dotKey(edj_t *args, void *agdata)
{
	edj_t *result;

	/* First argument may be anything.  Second must be a string */
	if (!args->first->next || args->first->next->type != EDJ_STRING)
		return edj_error_null(NULL, "dotKeyAction:The second argument to %s() must be a string", "dotKey");

	/* We'll be returning a modified copy of args->first */
	result = edj_copy(args->first);

	/* Apply the requested change */
	edj_dot_key(result, args->first->next->text);

	/* Return it */
	return result;
}

/**************************************************************************
 * The following are aggregate functions.  These are implemented as pairs *
 * of C functions -- jag_xxxx() to accumulate data from each row, and     *
 * jfn_xxx() to return the final result.                                  *
 **************************************************************************/

/* count(arg) count non-null and non-false values */
static edj_t *jfn_count(edj_t *args, void *agdata)
{
	return edj_from_int(*(int *)agdata);
}
static void jag_count(edj_t *args, void *agdata)
{
	if (edj_is_null(args->first))
		return;
	if (args->first->type == EDJ_BOOLEAN && !edj_is_true(args->first))
		return;
	(*(int *)agdata)++;
}

/* rowNumber(arg) returns a different value for each element in the group */
static edj_t *jfn_rowNumber(edj_t *args, void *agdata)
{
	int *counter = (int *)agdata;
	int tmp;
	char	buf[20], *p, base;

	/* First arg defines the counting style.  If it is null or false then
	 * no item is returned and the count isn't incremented.
	 */
	if (args->first->type == EDJ_NULL
	 || (args->first->type == EDJ_BOOLEAN && !edj_is_true(args->first)))
		return NULL;

	/* If it is a number, then add that to the counter */
	if (args->first->type == EDJ_NUMBER)
		return edj_from_int(edj_int(args->first) + (*counter)++);

	/* If it is 'a' or "A" then use upper or lowercase ASCII letters */
	if (args->first->type == EDJ_STRING) {
		base = args->first->text[0];
		switch (base) {
		case 'a':
		case 'A':
			p = &buf[sizeof buf];
			*--p = '\0';
			tmp = (*counter)++;
			do {
				*--p = base + tmp % 26;
				tmp /= 26;
			} while (tmp-- > 0);
			return edj_string(p, -1);

		/* Maybe put roman numerals here some day? case 'i'/'I'
		 * ivxlcdm: i,ii,iii,iv,v,vi,vii,viii,ix
		 */
		}
	}

	/* As a last resort, just return it as a 1-based number. */
	return edj_from_int(1 + (*counter)++);
}
static void jag_rowNumber(edj_t *args, void *agdata)
{
}

/* min(arg) returns the minimum value */
static edj_t *jfn_min(edj_t *args, void *agdata)
{
	agmaxdata_t *data = (agmaxdata_t *)agdata;

	/* NOTE: data->json and data->sval, if used, will be automatically freed */
	if (data->count == 0)
		return edj_null();
	if (data->json)
		return edj_copy(data->json);
	if (data->sval)
		return edj_string(data->sval, -1);
	return edj_from_double(data->dval);

}
static void jag_min(edj_t *args, void *agdata)
{
	agmaxdata_t *data = (agmaxdata_t *)agdata;

	/* If this is a number and we're comparing numbers ... */
	if (args->first->type == EDJ_NUMBER && !data->sval) {
		/* If this is first, or less than previous, use it */
		double d = edj_double(args->first);
		if (data->count == 0 || d < data->dval) {
			data->dval = d;
			if (data->json) {
				edj_free(data->json);
				data->json = NULL;
			}
			if (args->first->next) /* undeferred */
				data->json = edj_copy(args->first->next); /* undeferred */
		}
		data->count++;
	} else if (args->first->type == EDJ_STRING) {
		if (!data->sval || edj_mbs_casecmp(args->first->text, data->sval) < 0) {
			if (data->sval)
				free(data->sval);
			data->sval = strdup(args->first->text);
			if (data->json) {
				edj_free(data->json);
				data->json = NULL;
			}
			if (args->first->next) /* undeferred */
				data->json = edj_copy(args->first->next); /* undeferred */
		}
		data->count++;
	}
}

/* max(arg) returns the maximum value */
static edj_t *jfn_max(edj_t *args, void *agdata)
{
	agmaxdata_t *data = (agmaxdata_t *)agdata;

	/* NOTE: data->json and data->sval, if used, will be automatically freed */
	if (data->count == 0)
		return edj_null();
	if (data->json)
		return edj_copy(data->json);
	if (data->sval)
		return edj_string(data->sval, -1);
	return edj_from_double(data->dval);

}
static void jag_max(edj_t *args, void *agdata)
{
	agmaxdata_t *data = (agmaxdata_t *)agdata;

	/* If this is a number, and we're comparing numbers... */
	if (args->first->type == EDJ_NUMBER && !data->sval) {
		double d = edj_double(args->first);

		/* If this is first, or more than previous max, use it*/
		if (data->count == 0 || d > data->dval) {
			data->dval = d;
			if (data->json) {
				edj_free(data->json);
				data->json = NULL;
			}
			if (args->first->next) /* undeferred */
				data->json = edj_copy(args->first->next); /* undeferred */
		}
		data->count++;
	} else if (args->first->type == EDJ_STRING) {
		if (!data->sval || edj_mbs_casecmp(args->first->text, data->sval) > 0) {
			if (data->sval)
				free(data->sval);
			data->sval = strdup(args->first->text);
			if (data->json) {
				edj_free(data->json);
				data->json = NULL;
			}
			if (args->first->next) /* undeferred */
				data->json = edj_copy(args->first->next); /* undeferred */
		}
		data->count++;
	}
}

/* avg(arg) returns the average value of arg */
static edj_t *jfn_avg(edj_t *args, void *agdata)
{
	agdata_t *data = (agdata_t *)agdata;

	if (data->count == 0)
		return edj_null();
	return edj_from_double(data->val / (double)data->count);
}
static void jag_avg(edj_t *args, void *agdata)
{
	agdata_t *data = (agdata_t *)agdata;

	if (args->first->type == EDJ_NUMBER) {
		double d = edj_double(args->first);
		if (data->count == 0)
			data->val = d;
		else
			data->val += d;
		data->count++;
	}
}

/* sum(arg) returns the sum of arg */
static edj_t *jfn_sum(edj_t *args, void *agdata)
{
	agdata_t *data = (agdata_t *)agdata;

	if (data->count == 0)
		return edj_from_int(0);
	return edj_from_double(data->val);
}
static void jag_sum(edj_t *args, void *agdata)
{
	agdata_t *data = (agdata_t *)agdata;

	if (args->first->type == EDJ_NUMBER) {
		double d = edj_double(args->first);
		if (data->count == 0)
			data->val = d;
		else
			data->val += d;
		data->count++;
	}
}

/* product(arg) returns the product of arg */
static edj_t *jfn_product(edj_t *args, void *agdata)
{
	agdata_t *data = (agdata_t *)agdata;

	if (data->count == 0)
		return edj_from_int(1);
	return edj_from_double(data->val);
}
static void jag_product(edj_t *args, void *agdata)
{
	agdata_t *data = (agdata_t *)agdata;

	if (args->first->type == EDJ_NUMBER) {
		double d = edj_double(args->first);
		if (data->count == 0)
			data->val = d;
		else
			data->val *= d;
		data->count++;
	}
}

/* any(arg) returns true if any row's arg is true */
static edj_t *jfn_any(edj_t *args, void *agdata)
{
	int i = *(int *)agdata;
	return edj_boolean(i);
}
static void jag_any(edj_t *args, void *agdata)
{
	int *refi = (int *)agdata;
	*refi |= edj_is_true(args->first);
}

/* all(arg) returns true if all of row's arg is true */
static edj_t *jfn_all(edj_t *args, void *agdata)
{
	int i = *(int *)agdata;
	return edj_boolean(!i);
}
static void jag_all(edj_t *args, void *agdata)
{
	int *refi = (int *)agdata;

	*refi |= !edj_is_true(args->first);
}


/* Return column statistics about a table (array of objects) */
static edj_t *jfn_explain(edj_t *args, void *agdata)
{
	edj_t *stats = *(edj_t **)agdata;

	/* Don't free the memory -- we're returning it */
	*(edj_t **)agdata = NULL;

	if (!stats)
		stats = edj_null();
	return stats;
}

static void jag_explain(edj_t *args, void *agdata)
{
	edj_t *stats = *(edj_t **)agdata;
	int depth = 0;

	/* If second parameter is given and is true, then recursively explain
	 * any embedded objects or arrays of objects.
	 */
	if (args->first->next && edj_is_true(args->first->next)) /* undeferred */
		depth = -1;
	stats = edj_explain(stats, args->first, depth);

	*(edj_t **)agdata = stats;
}



/* Write an array out to a file */
static edj_t *jfn_writeArray(edj_t *args, void *agdata)
{
	FILE *fp = *(FILE **)agdata;
	if (fp == EDJ_NOFILE)
		return edj_error_null(NULL, "writeArrayFile:%s() could not open file for writing", "writeArray");
	if (fp) {
		fputs("\n]\n", fp);
		return edj_null();
		/* Note: fp will be closed automatically via EDJFUNC_FCLOSE */
	}
	return edj_null();
}

static void jag_writeArray(edj_t *args, void *agdata)
{
	FILE *fp = *(FILE **)agdata;
	edj_t	*item;
	char    *ser;

	/* If we tried to open the file but failed, do nothing.  Later we'll
	 * return an error message about that.
	 */
	if (fp == EDJ_NOFILE)
		return;

	/* For "null" or "false", do nothing.  For "true" we'd *like* to
	 * substitute "this" but unfortunately we don't have access to the
	 * context.
	 */
	item = args->first;
	if (item->type == EDJ_BOOLEAN) {
		if (!edj_is_true(item))
			return;
	}
	if (!fp) {
		if (args->first->next && args->first->next->type == EDJ_STRING) /* undeferred */ {
			fp = fopen(args->first->next->text, "w"); /* undeferred */
			if (fp == NULL)
				fp = EDJ_NOFILE;
		} else
			fp = stdout;
		*(FILE **)agdata = fp;
		if (fp == EDJ_NOFILE)
			return;
		fputs("[\n  ", fp);
	} else {
		fputs(",\n  ", fp);
	}

	/* Write this item */
	ser = edj_serialize(item, NULL);
	fwrite(ser, strlen(ser), 1, fp);
	free(ser);
}

/* Collect non-null items in an array */
static edj_t *jfn_arrayAgg(edj_t *args, void *agdata)
{
	edj_t *result = *(edj_t **)agdata;
	if (!result)
		return edj_array();
	return edj_copy(result);
}
static void  jag_arrayAgg(edj_t *args, void *agdata)
{
	edj_t *result = *(edj_t **)agdata;
	if (!result)
		result = edj_array();
	if (!edj_is_null(args->first))
		edj_append(result, edj_copy(args->first));
	*(edj_t **)agdata = result;
}


/* objectAgg(key,value) Collect key/value pairs into an object. */
static edj_t *jfn_objectAgg(edj_t *args, void *agdata)
{
	edj_t *result = *(edj_t **)agdata;
	if (!result)
		return edj_object();
	return edj_copy(result);
}
static void  jag_objectAgg(edj_t *args, void *agdata)
{
	edj_t *result = *(edj_t **)agdata;
	if (!result)
		result = edj_object();
	if (args->first->type == EDJ_STRING && *args->first->text && args->first->next) /* undeferred */
		edj_append(result, edj_key(args->first->text, edj_copy(args->first->next))); /* undeferred */
	*(edj_t **)agdata = result;
}

/* join(str, delim) Concatenate a series of strings into a single big string.
 * The delim is optional and defaults to ",".
 */
static edj_t *jfn_join(edj_t *args, void *agdata)
{
	agjoindata_t *data = (agjoindata_t *)agdata;

	/* Return the accumulated string.  If no string, return "" */
	if (data->ag)
		return edj_string(data->ag, -1);
	else
		return edj_string("", 0);
}
static void  jag_join(edj_t *args, void *agdata)
{
	char	*text, *mustfree, *delim;
	char	buf[40];
	agjoindata_t *data = (agjoindata_t *)agdata;
	size_t	newlen;

	/* Get the text.  Skip null, but get text for anything else */
	mustfree = NULL;
	switch (args->first->type) {
	case EDJ_NULL:
		return;
	case EDJ_STRING:
	case EDJ_BOOLEAN:
		text = args->first->text;
		break;
	case EDJ_NUMBER:
		if (*args->first->text)
			text = args->first->text; /* number in text format */
		else {
			if (args->first->text[1] == 'i')
				snprintf(buf, sizeof buf, "%i", EDJ_INT(args->first));
			else
				snprintf(buf, sizeof buf, "%g", EDJ_DOUBLE(args->first));
			text = buf;
		}
		break;
	default:
		text = mustfree = edj_serialize(args->first, NULL);
	}

	/* First string? */
	if (data->ag == NULL) {
		/* The first call always stores a string unchanged */
		data->size = (strlen(text) | 0xff) + 1;
		data->ag = malloc(data->size);
		strcpy(data->ag, text);
	} else {
		/* Get the delimiter, default to "," */
		if (args->first->next && args->first->next->type == EDJ_STRING) /* undeferred */
			delim = args->first->next->text; /* undeferred */
		else
			delim = ",";

		/* Maybe need to reallocate */
		newlen = strlen(data->ag) + strlen(delim) + strlen(text);
		if (newlen + 1 > data->size) {
			data->size = (newlen | 0x1ff) + 1;
			data->ag = realloc(data->ag, data->size);
		}

		/* Append the delimiter and text */
		strcat(data->ag, delim);
		strcat(data->ag, text);
	}

	/* Clean up */
	if (mustfree)
		free(mustfree);
}
