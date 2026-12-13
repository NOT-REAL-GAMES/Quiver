/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "editor_completion.h"
#include "editor_script.h"
#include "node_components.h"
#include "quiverscript_builtins.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* An incomplete expression is the normal input here. Read declarations up to
 * the cursor, skipping closed scopes and keeping the open ones. Tokens borrow
 * text for this query only. No source pointers survive an edit or tab close. */
enum
{
	WORD = 256,
	VALUE,
	ARROW
};
typedef struct
{
	const char *text;
	size_t		len, match;
	int			kind;
} token_t;

typedef struct
{
	token_t *items;
	size_t	 n, capacity;
} tokens_t;

static bool Ident (unsigned char c)
{
	return isalnum (c) || c == '_';
}

static bool Is (token_t token, const char *name)
{
	return token.kind == WORD && strlen (name) == token.len && !memcmp (token.text, name, token.len);
}

static bool Equal (token_t a, token_t b)
{
	return a.len && a.len == b.len && !memcmp (a.text, b.text, a.len);
}

/* Pair braces and parentheses while lexing. Unmatched opening delimiters
 * retain SIZE_MAX. Keep two empty lookahead tokens at EOF. */
static bool Tokenize (tokens_t *tokens, const char *p, const char *end, bool active)
{
	size_t brace = SIZE_MAX, paren = SIZE_MAX;
	tokens->n = 0;
	while (p < end)
	{
		const char *first = p;
		int			kind = (unsigned char)*p++;
		if (isspace (kind)) continue;
		if (kind == '/' && p < end && *p == '/')
		{
			while (p < end && *p != '\n' && *p != '\r') ++p;
			if (p == end && active) return false;
			continue;
		}
		if (kind == '/' && p < end && *p == '*')
		{
			++p;
			while (end - p >= 2 && (p[0] != '*' || p[1] != '/')) ++p;
			if (end - p < 2)
			{
				if (active) return false;
				break;
			}
			p += 2;
			continue;
		}
		if (kind == '"' || kind == '\'')
		{
			while (p < end && *p != kind && *p != '\n' && *p != '\r')
			{
				if (*p == '\\' && end - p >= 2) ++p;
				++p;
			}
			if (p == end && active) return false;
			if (p < end) ++p;
			kind = VALUE;
		}
		else if (kind == '-' && p < end && *p == '>')
		{
			++p;
			kind = ARROW;
		}
		else if (Ident (kind) || kind == '$')
		{
			kind = isdigit (kind) ? VALUE : WORD;
			while (p < end && Ident (*p)) ++p;
		}

		if (tokens->n + 2 >= tokens->capacity)
		{
			size_t cap = tokens->capacity ? tokens->capacity * 2 : 256;
			if (cap < tokens->capacity || cap > SIZE_MAX / sizeof (token_t)) return false;
			token_t *items = realloc (tokens->items, cap * sizeof (*items));
			if (!items) return false;
			tokens->items = items;
			tokens->capacity = cap;
		}
		size_t	 i = tokens->n++;
		token_t *t = tokens->items;
		t[i] = (token_t){first, (size_t)(p - first), SIZE_MAX, kind};
		if (kind == '{' || kind == '(')
		{
			size_t *top = kind == '{' ? &brace : &paren;
			t[i].match = *top;
			*top = i;
		}
		if (kind == '}' || kind == ')')
		{
			size_t *top = kind == '}' ? &brace : &paren;
			if (*top != SIZE_MAX)
			{
				t[i].match = *top;
				*top = t[*top].match;
				t[t[i].match].match = i;
			}
		}
	}
	while (brace != SIZE_MAX)
	{
		size_t i = brace;
		brace = tokens->items[i].match;
		tokens->items[i].match = SIZE_MAX;
	}
	while (paren != SIZE_MAX)
	{
		size_t i = paren;
		paren = tokens->items[i].match;
		tokens->items[i].match = SIZE_MAX;
	}
	if (tokens->items) memset (tokens->items + tokens->n, 0, 2 * sizeof (token_t));
	return true;
}

typedef enum
{
	NORMAL,
	ENTITY_FIELDS,
	COMPONENTS,
	COMPONENT_FIELDS,
	STORIES
} context_t;
typedef enum
{
	LOCAL,
	PARAMETER,
	GLOBAL,
	FIELD,
	COMPONENT,
	MEMBER,
	STORY
} scope_t;

typedef struct
{
	const char			*prefix;
	size_t				 length;
	context_t			 context;
	token_t				 owner, receiver;
	bool				 qs, current, bad_receiver, field_receiver, string_field;
	const token_t		*excluded;
	size_t				 excluded_count;
	editor_completion_t *rows;
	unsigned char		*ranks;
	size_t				 count, capacity;
} query_t;

static bool Context (query_t *q, token_t *t, size_t n)
{
	if (q->length && *q->prefix == '$')
	{
		q->context = STORIES;
		return q->qs;
	}
	if (!n) return true;
	if (t[n - 1].kind == '.')
	{
		if (n >= 4 && t[n - 3].kind == ARROW)
		{
			if (!q->qs || t[n - 2].kind != WORD || t[n - 4].kind != WORD || (n >= 5 && t[n - 5].kind == '.')) return false;
			q->context = COMPONENT_FIELDS;
			q->owner = t[n - 2];
			q->receiver = t[n - 4];
		}
		else
		{
			if (n < 2 || (t[n - 2].kind != WORD && t[n - 2].kind != ')')) return false;
			q->context = ENTITY_FIELDS;
			size_t receiver = n - 2;
			if (t[receiver].kind == ')' && t[receiver].match < receiver && t[receiver].match) receiver = t[receiver].match - 1;
			q->receiver = t[receiver];
			q->field_receiver = receiver && t[receiver - 1].kind == '.';
		}
		return true;
	}
	if (t[n - 1].kind == ARROW)
	{
		if (!q->qs || n < 2 || t[n - 2].kind != WORD || (n >= 3 && t[n - 3].kind == '.')) return false;
		q->context = COMPONENTS;
		q->receiver = t[n - 2];
		return true;
	}
	/* Component filters and component arguments are names, not expressions. */
	if (q->qs)
	{
		for (size_t i = n; i > 0;)
		{
			token_t tok = t[--i];
			if (Is (tok, "with") || Is (tok, "without"))
			{
				q->context = COMPONENTS;
				q->excluded = t + i + 1;
				q->excluded_count = n - i - 1;
			}
			if (tok.kind != WORD && tok.kind != ',') break;
		}
	}
	if (t[n - 1].kind == ',')
	{
		for (size_t i = n - 1; i > 0;)
		{
			token_t tok = t[--i];
			if (tok.kind == ')' && tok.match != SIZE_MAX) i = tok.match;
			if (tok.kind == ';' || tok.kind == ',' || tok.kind == '{') break;
			if (tok.kind != '(' || !i) continue;
			token_t fn = t[i - 1];
			if (Is (fn, "find"))
			{
				q->context = ENTITY_FIELDS;
				q->string_field = true;
			}
			if (q->qs && (Is (fn, "ecs_add") || Is (fn, "ecs_has") || Is (fn, "ecs_remove"))) q->context = COMPONENTS;
			break;
		}
	}
	return true;
}

static int Compare (const char *a, const char *b)
{
	const char *left = a, *right = b;
	while (*a && tolower ((unsigned char)*a) == tolower ((unsigned char)*b)) ++a, ++b;
	int diff = tolower ((unsigned char)*a) - tolower ((unsigned char)*b);
	return diff ? diff : strcmp (left, right);
}

/* Keep the best capacity matches. A closer declaration replaces one it
 * shadows, and a prototype and its definition occupy a single row. */
static editor_completion_t *Insert (query_t *q, const char *name, unsigned rank)
{
	size_t pos = 0;
	for (; pos < q->count; ++pos)
	{
		if (rank < q->ranks[pos]) break;
		if (rank > q->ranks[pos] && !strcmp (name, q->rows[pos].name)) return NULL;
		if (rank == q->ranks[pos] && Compare (name, q->rows[pos].name) <= 0) break;
	}
	if (pos == q->capacity) return NULL;
	size_t last = pos;
	while (last < q->count && strcmp (name, q->rows[last].name)) ++last;
	if (last == q->count)
	{
		if (q->count < q->capacity) ++q->count;
		last = q->count - 1;
	}
	if (last > pos)
	{
		memmove (q->rows + pos + 1, q->rows + pos, (last - pos) * sizeof (*q->rows));
		memmove (q->ranks + pos + 1, q->ranks + pos, last - pos);
	}
	q->ranks[pos] = (unsigned char)rank;
	editor_completion_t *row = &q->rows[pos];
	strcpy (row->name, name);
	return row;
}

static void Signature (editor_completion_t *row, const token_t *args, size_t count)
{
	size_t used = (size_t)snprintf (row->detail, sizeof (row->detail), "%s %s(", row->type, row->name);
	for (size_t i = 0; i < count && used < sizeof (row->detail); ++i)
	{
		bool space = i && (args[i - 1].kind == ',' || (args[i].kind == WORD && args[i - 1].kind != '.' && args[i - 1].kind != '('));
		if (args[i].len >= sizeof (row->detail)) break;
		used += (size_t)snprintf (row->detail + used, sizeof (row->detail) - used, "%s%.*s", space ? " " : "", (int)args[i].len, args[i].text);
	}
	if (used < sizeof (row->detail)) snprintf (row->detail + used, sizeof (row->detail) - used, ")");
}

static void Offer (query_t *q, token_t name, const char *type, scope_t scope, const token_t *args, size_t nargs)
{
	if (scope == MEMBER && q->context != COMPONENT_FIELDS) return;
	if (scope == FIELD && q->context != ENTITY_FIELDS) return;
	if (scope != MEMBER && (scope == FIELD) == q->field_receiver && Equal (name, q->receiver)) q->bad_receiver = strcmp (type, "entity") != 0;
	if (q->string_field && strcmp (type, "string")) return;
	if (q->context == ENTITY_FIELDS && scope != FIELD) return;
	if (q->context == COMPONENT_FIELDS && scope != MEMBER) return;
	if (q->context == COMPONENTS && scope != COMPONENT) return;
	if ((q->context == STORIES) != (scope == STORY)) return;
	for (size_t i = 0; i < q->excluded_count; ++i)
		if (Equal (name, q->excluded[i])) return;

	char spelling[sizeof (q->rows->name)];
	if (!name.len || name.len >= sizeof (spelling)) return;
	if (q->length > name.len && (q->prefix[name.len] != '_' || q->length > name.len + 2)) return;
	unsigned rank = scope == LOCAL ? 0 : scope == PARAMETER ? 1 : q->current ? 2 : 3;
	for (size_t i = 0; i < name.len && i < q->length; ++i)
	{
		if (q->prefix[i] == name.text[i]) continue;
		if (tolower ((unsigned char)q->prefix[i]) != tolower ((unsigned char)name.text[i])) return;
		rank |= 8;
	}
	memcpy (spelling, name.text, name.len);
	spelling[name.len] = 0;
	bool vector = !args && !strcmp (type, "vector") && name.len + 2 < sizeof (spelling);
	for (int axis = -1; axis < (vector ? 3 : 0); ++axis)
	{
		if (axis < 0 && q->length > name.len) continue;
		if (axis >= 0)
		{
			if (q->length == name.len + 2 && tolower ((unsigned char)q->prefix[name.len + 1]) != 'x' + axis) continue;
			spelling[name.len] = '_';
			spelling[name.len + 1] = (char)('x' + axis);
			spelling[name.len + 2] = 0;
		}
		/* Keep whole vectors ahead of generated parts for a blank query. */
		editor_completion_t *row = Insert (q, spelling, rank + (axis >= 0 && !q->length ? 4 : 0));
		if (!row) continue;
		snprintf (row->type, sizeof (row->type), "%s", axis >= 0 ? "float" : type);
		if (args)
			Signature (row, args, nargs);
		else
		{
			static const char *const labels[] = {"local ", "parameter ", "", "field ", "", "field ", "story "};
			snprintf (row->detail, sizeof (row->detail), "%s%s %s", labels[scope], row->type, row->name);
		}
	}
}

static const char *TypeName (token_t token)
{
	static const char *const names[] = {"float", "vector", "entity", "string", "void", "bool", "int"};
	if (token.kind == WORD)
		for (size_t i = 0; i < sizeof (names) / sizeof (*names); ++i)
			if (Is (token, names[i])) return names[i];
	return NULL;
}

static void Parameters (query_t *q, const token_t *t, size_t first, size_t close)
{
	for (size_t i = first; i < close; ++i)
	{
		const char *type = TypeName (t[i]);
		if (!type) continue;
		/* QuakeC permits function parameters such as void(entity e) fn. */
		const token_t *args = NULL;
		size_t		   nargs = 0;
		if (t[i + 1].kind == '(' && t[i + 1].match < close)
		{
			args = t + i + 2;
			nargs = t[i + 1].match - i - 2;
			i = t[i + 1].match;
		}
		if (t[i + 1].kind == WORD) Offer (q, t[++i], type, PARAMETER, args, nargs);
	}
}

static const char *FieldType (char kind)
{
	return kind == 'v' ? "vector" : kind == 's' ? "string" : kind == 'e' ? "entity" : kind == 'b' ? "bool" : "float";
}

/* Keep component names and fields consistent with Add Component and the
 * Inspector, without publishing a partially edited script to the map. */
static void ScriptComponents (query_t *q, const char *text, size_t length)
{
	editor_script_registry_t reg;
	EditorScript_Parse (&reg, text, length);
	for (int i = 0; i < reg.count; ++i)
	{
		const editor_script_component_t *component = &reg.items[i];
		token_t name = {component->name, strlen (component->name), 0, WORD};
		Offer (q, name, "component", COMPONENT, NULL, 0);
		if (!Equal (name, q->owner)) continue;
		for (int j = 0; j < component->nfields; ++j)
		{
			const editor_script_field_t *field = &component->fields[j];
			Offer (q, (token_t){field->name, strlen (field->name), 0, WORD}, FieldType (field->kind), MEMBER, NULL, 0);
		}
	}
}

static void Declarations (query_t *q, const tokens_t *tokens, bool qs)
{
	const token_t *t = tokens->items;
	size_t		   n = tokens->n;
	bool		   local = false;
	for (size_t i = 0; i < n;)
	{
		if (t[i].kind == '{')
		{
			if (t[i].match < n)
				i = t[i].match + 1;
			else if (!q->current)
				break;
			else
			{
				local = true;
				++i;
			}
			continue;
		}
		if (qs && Is (t[i], "component") && t[i + 1].kind == WORD)
		{
			i += 2;
			if (i < n && t[i].kind == '{') i = t[i].match < n ? t[i].match + 1 : n;
			continue;
		}
		bool		system = qs && Is (t[i], "system");
		const char *type = system ? "system" : TypeName (t[i]);
		if (!type)
		{
			++i;
			continue;
		}
		bool field = !qs && i && t[i - 1].kind == '.';
		++i;
		/* QuakeC: void(entity ent) fn = {...};
		 * QuiverScript: void fn(entity ent) {...} */
		bool qc_function = t[i].kind == '(';
		if (qc_function || (t[i].kind == WORD && t[i + 1].kind == '('))
		{
			size_t open = qc_function ? i : i + 1;
			size_t close = t[open].match;
			if (close >= n) break;
			token_t name = t[qc_function ? close + 1 : i];
			if (name.kind == WORD) Offer (q, name, type, field ? FIELD : GLOBAL, t + open + 1, close - open - 1);
			i = close + (qc_function ? 2 : 1);
			/* Skip QC frame initializers and system filters. A declaration
			 * without a body introduces no local parameters. */
			while (i < n && t[i].kind != '{' && t[i].kind != ';' && !TypeName (t[i])) ++i;
			if (q->current && i < n && t[i].kind == '{' && t[i].match >= n) Parameters (q, t, open + 1, close);
			continue;
		}
		while (i < n && t[i].kind == WORD)
		{
			Offer (q, t[i++], type, local ? LOCAL : field ? FIELD : GLOBAL, NULL, 0);
			if (t[i].kind == '=')
			{
				++i;
				while (i < n && t[i].kind != ';' && t[i].kind != ',' && t[i].kind != '{' && !TypeName (t[i]))
				{
					if (t[i].kind == '(' && t[i].match < n) i = t[i].match;
					++i;
				}
			}
			if (t[i].kind != ',') break;
			++i;
		}
	}
}

static void EngineComponents (query_t *q)
{
	/* Native stress markers are system filters only. They have no script
	 * layout and the compiler does not declare variables for their names. */
	if (q->excluded)
	{
		Offer (q, (token_t){"Marker", 6, 0, WORD}, "component", COMPONENT, NULL, 0);
		Offer (q, (token_t){"RippleMarker", 12, 0, WORD}, "component", COMPONENT, NULL, 0);
	}
	for (int i = 0; i < NODE_COMP_COUNT; ++i)
	{
		const node_component_def_t *def = &node_component_defs[i];
		token_t						name = {def->name, strlen (def->name), 0, WORD};
		Offer (q, name, "component", COMPONENT, NULL, 0);
		if (!Equal (q->owner, name)) continue;
		const char *field = def->fields;
		for (const char *kind = def->layout; *kind; ++kind)
		{
			const char *type = FieldType (*kind);
			size_t		len = strcspn (field, " ");
			Offer (q, (token_t){field, len, 0, WORD}, type, MEMBER, NULL, 0);
			field += len;
			if (*field) ++field;
		}
	}
}

static bool IsScript (const char *path)
{
	const char *suffix = path ? strrchr (path, '.') : NULL;
	return suffix && !strcmp (suffix, ".qs");
}

size_t EditorCompletion_Query (
	const editor_completion_source_t *sources, size_t count, size_t active, size_t cursor, editor_completion_t *results, size_t capacity, size_t *start,
	size_t *end)
{
	if (start) *start = cursor;
	if (end) *end = cursor;
	if (!sources || active >= count || !sources[active].text || !capacity || !results || capacity > SIZE_MAX / sizeof (*results)) return 0;
	const char *text = sources[active].text;
	if (cursor > strlen (text)) return 0;
	size_t left = cursor, right = cursor;
	while (left && Ident (text[left - 1])) --left;
	while (Ident (text[right])) ++right;
	if (left && text[left - 1] == '$') --left;
	if (start) *start = left;
	if (end) *end = right;
	if (isdigit ((unsigned char)text[left])) return 0;

	tokens_t current = {0}, prior = {0};
	query_t	 q = {.prefix = text + left, .length = cursor - left, .qs = IsScript (sources[active].path), .rows = results, .capacity = capacity};
	size_t	 written = 0;
	if (!Tokenize (&current, text, text + left, true) || !Context (&q, current.items, current.n)) goto done;
	q.ranks = malloc (capacity);
	if (!q.ranks) goto done;
	if (q.context == STORIES)
	{
		for (size_t i = 0; i < current.n; ++i)
			if (current.items[i].kind == WORD && current.items[i].text[0] == '$') Offer (&q, current.items[i], "float", STORY, NULL, 0);
	}
	else
	{
		for (size_t i = 0; i < active; ++i)
		{
			const char *source = sources[i].text;
			if (!source || IsScript (sources[i].path)) continue;
			if (!Tokenize (&prior, source, source + strlen (source), false)) goto done;
			Declarations (&q, &prior, false);
		}
		if (q.qs)
		{
			EngineComponents (&q);
			if (q.context == NORMAL)
			{
				if (!Tokenize (&prior, quiverscript_builtins, quiverscript_builtins + sizeof (quiverscript_builtins) - 1, false)) goto done;
				Declarations (&q, &prior, false);
			}
		}
		q.current = true;
		if (q.qs) ScriptComponents (&q, text, left);
		Declarations (&q, &current, q.qs);
	}
	if (!q.bad_receiver) written = q.count;
done:
	free (q.ranks);
	free (current.items);
	free (prior.items);
	return written;
}

static bool OutlineName (token_t token)
{
	return token.kind == WORD && token.text[0] != '$';
}

static void OutlineAdd (editor_outline_symbol_t *results, size_t capacity, size_t *count, const char *text, token_t name, const char *kind)
{
	if (!OutlineName (name) || name.len >= sizeof (results->name)) return;
	if (results && *count < capacity)
	{
		editor_outline_symbol_t *symbol = &results[*count];
		memcpy (symbol->name, name.text, name.len);
		symbol->name[name.len] = 0;
		symbol->kind = kind;
		symbol->offset = (size_t)(name.text - text);
	}
	++*count;
}

/* Skip initializers and system filters until the next declaration or body.
 * Brackets occur in QuakeC frame annotations and array declarators. */
static size_t OutlineTail (const token_t *t, size_t i, size_t n, bool comma)
{
	size_t brackets = 0;
	for (; i < n; ++i)
	{
		if (t[i].kind == ';' || t[i].kind == '{' || (comma && !brackets && t[i].kind == ',')) break;
		if (t[i].kind == '[') ++brackets;
		if (t[i].kind == ']' && brackets) --brackets;
		if (t[i].kind == '(')
		{
			if (t[i].match >= n) return n;
			i = t[i].match;
		}
	}
	return i;
}

static const char *OutlineDirectiveEnd (const char *p)
{
	/* A continued directive can contain tokens which look like declarations. */
	for (;;)
	{
		const char *end = p + strcspn (p, "\r\n");
		if (end == p || !*end || end[-1] != '\\') return end;
		p = end + (end[0] == '\r' && end[1] == '\n' ? 2 : 1);
	}
}

size_t EditorCompletion_Outline (const char *text, bool qs, editor_outline_symbol_t *results, size_t capacity)
{
	if (!text) return 0;
	tokens_t tokens = {0};
	if (!Tokenize (&tokens, text, text + strlen (text), false))
	{
		free (tokens.items);
		return 0;
	}
	const token_t *t = tokens.items;
	const size_t   n = tokens.n;
	size_t		   count = 0;
	for (size_t i = 0; i < n;)
	{
		if (t[i].kind == '{' || t[i].kind == '(')
		{
			i = t[i].match < n ? t[i].match + 1 : n;
			continue;
		}
		if (t[i].kind == '#')
		{
			const char *end = OutlineDirectiveEnd (t[i].text);
			if (i + 2 < n && Is (t[i + 1], "define") && t[i + 2].text < end)
				OutlineAdd (results, capacity, &count, text, t[i + 2], "Macro");
			do
				++i;
			while (i < n && t[i].text < end);
			continue;
		}

		bool persisted = qs && Is (t[i], "persist");
		if (persisted && ++i == n) break;
		const char *special = NULL;
		if (qs)
		{
			if (Is (t[i], "component")) special = "Component";
			else if (Is (t[i], "system")) special = "System";
			else if (Is (t[i], "on")) special = "Event";
		}
		if (special && OutlineName (t[i + 1]))
		{
			OutlineAdd (results, capacity, &count, text, t[i + 1], special);
			i = OutlineTail (t, i + 2, n, false);
			continue;
		}
		if (!TypeName (t[i]))
		{
			++i;
			continue;
		}

		bool field = !qs && i && t[i - 1].kind == '.';
		bool qc_function = !qs && t[i + 1].kind == '(';
		++i;
		if (qc_function) i = t[i].match < n ? t[i].match + 1 : n;
		while (i < n && OutlineName (t[i]))
		{
			const token_t name = t[i++];
			bool		  named_function = t[i].kind == '(';
			if (named_function) i = t[i].match < n ? t[i].match + 1 : n;
			const char *kind = "Global";
			if (field) kind = "Field";
			else if (qc_function || named_function) kind = "Function";
			else if (persisted) kind = "Persistent";
			OutlineAdd (results, capacity, &count, text, name, kind);
			if (i < n && (t[i].kind == '=' || t[i].kind == '[')) i = OutlineTail (t, i, n, true);
			if (i == n || t[i].kind != ',') break;
			++i;
		}
	}
	free (tokens.items);
	return count;
}
