/*******************************************************************************
 * bitdht/bdencode.cc                                                          *
 *                                                                             *
 * BitDHT: An Flexible DHT library.                                            *
 *                                                                             *
 * Copyright 2011 by Robert Fernie <bitdht@lunamutt.com>                       *
 *                by Mike Frysinger <vapier@gmail.com>                         *
 *                                                                             *
 * This program is free software: you can redistribute it and/or modify        *
 * it under the terms of the GNU Affero General Public License as              *
 * published by the Free Software Foundation, either version 3 of the          *
 * License, or (at your option) any later version.                             *
 *                                                                             *
 * This program is distributed in the hope that it will be useful,             *
 * but WITHOUT ANY WARRANTY; without even the implied warranty of              *
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the                *
 * GNU Affero General Public License for more details.                         *
 *                                                                             *
 * You should have received a copy of the GNU Affero General Public License    *
 * along with this program. If not, see <https://www.gnu.org/licenses/>.       *
 *                                                                             *
 *******************************************************************************/

/*
 * This implementation isn't optimized at all as I wrote it to support
 * a bogus system.  I have no real interest in this format.  Feel free
 * to send me patches (so long as you don't copyright them and you release
 * your changes into the public domain as well).
 */

#include <stdio.h>
#include <stdlib.h> /* malloc() realloc() free() strtoll() */
#include <string.h> /* memset() */
#include "util/bdstring.h"

#include "bitdht/bencode.h"

/***
 * #define BE_DEBUG_DECODE 1
 * #define BE_DEBUG 1 // controlled from Makefile too.
 ***/

#ifdef BE_DEBUG_DECODE 
	#include <stdio.h> /* debug */
#endif

static be_node *be_alloc(be_type type)
{
	be_node *ret = (be_node *) malloc(sizeof(*ret));
	if (ret) {
		memset(ret, 0x00, sizeof(*ret));
		ret->type = type;
	}
	return ret;
}

/* At most this many lists and dictionaries inside one another. DHT messages
 * use three. */
#define BE_MAX_DEPTH 16

static inline void _be_free_str(char *str);

/* Reads a decimal integer. Never reads at or after *data + *data_len.
 * Returns 1 and moves *data past the digits, or 0 when there is no digit
 * or the value is outside -(2^63 - 1) .. 2^63 - 1. */
static int _be_decode_int(const char **data, long long *data_len, long long *value)
{
	const char *p = *data;
	long long rem = *data_len;
	unsigned long long acc = 0;
	const unsigned long long limit = 0x7fffffffffffffffULL;
	int negative = 0;
	int digits = 0;

	if (rem > 0 && *p == '-') {
		negative = 1;
		++p;
		--rem;
	}

	while (rem > 0 && *p >= '0' && *p <= '9') {
		unsigned int d = (unsigned int) (*p - '0');
		if (acc > (limit - d) / 10)
			return 0;
		acc = acc * 10 + d;
		++digits;
		++p;
		--rem;
	}

	if (!digits)
		return 0;

	*value = negative ? -(long long) acc : (long long) acc;
	*data = p;
	*data_len = rem;

#ifdef BE_DEBUG_DECODE
	fprintf(stderr, "bencode::_be_decode_int(pnt: %p, rem: %lld) = %lld\n", *data, *data_len, *value);
#endif
	return 1;
}

long long be_str_len(be_node *node)
{
	long long ret = 0;
	if (node->val.s)
		memcpy(&ret, node->val.s - sizeof(ret), sizeof(ret));
	return ret;
}

static char *_be_decode_str(const char **data, long long *data_len)
{
#ifdef BE_DEBUG_DECODE 
	fprintf(stderr, "bencode::_be_decode_str(pnt: %p, rem: %lld)\n", *data, *data_len);
#endif
	long long sllen;
	size_t len;
	char *_ret;
	char *ret;

	/* a length starts with a digit: no sign */
	if (*data_len <= 0 || **data < '0' || **data > '9')
		return NULL;

	if (!_be_decode_int(data, data_len, &sllen))
		return NULL;

	/* the length is followed by ':' and by that many bytes */
	if (sllen < 0 || *data_len < 1 || **data != ':' || sllen > *data_len - 1)
	{
#ifdef BE_DEBUG_DECODE 
		fprintf(stderr, "bencode::_be_decode_str() reject bad length or missing :\n");
#endif
		return NULL;
	}

	len = (size_t) sllen;

	_ret = (char *) malloc(sizeof(sllen) + len + 1);
	if (_ret == NULL)
	{
		fprintf(stderr, "(EE) bencode::_be_decode_str(): "
		                "ERROR. cannot allocate memory for %lu bytes.\n"
		        , (unsigned long) (len + 1 + sizeof(sllen)));
		return NULL;
	}

	memcpy(_ret, &sllen, sizeof(sllen));
	ret = _ret + sizeof(sllen);
	memcpy(ret, *data + 1, len);
	ret[len] = '\0';
	*data += len + 1;
	*data_len -= len + 1;

#ifdef BE_DEBUG_DECODE 
	fprintf(stderr, "bencode::_be_decode_str() read %lu bytes\n", (unsigned long) (len + 1));
#endif
	return ret;
}

/* Decodes one element. *data_len is the number of bytes left at *data and
 * no byte is read once it reaches zero. depth is the number of lists and
 * dictionaries the element is in. */
static be_node *_be_decode(const char **data, long long *data_len, int depth)
{
#ifdef BE_DEBUG_DECODE 
	fprintf(stderr, "bencode::_be_decode(pnt: %p, rem: %lld)\n", *data, *data_len);
#endif
	be_node *ret = NULL;

	if (*data_len <= 0)
	{
#ifdef BE_DEBUG_DECODE 
		fprintf(stderr, "bencode::_be_decode() reject: no data left\n");
#endif
		return ret;
	}

	if ((**data == 'l' || **data == 'd') && depth >= BE_MAX_DEPTH)
	{
#ifdef BE_DEBUG_DECODE 
		fprintf(stderr, "bencode::_be_decode() reject: nested too deep\n");
#endif
		return ret;
	}

	switch (**data) {
		/* lists */
		case 'l': {
			unsigned int i = 0;
#ifdef BE_DEBUG_DECODE 
			fprintf(stderr, "bencode::_be_decode() found list\n");
#endif

			ret = be_alloc(BE_LIST);
			if (ret == NULL)
				return NULL;

			/* the array always ends with a NULL entry, be_free() relies on it */
			ret->val.l = (be_node **) malloc(sizeof(*ret->val.l));
			if (ret->val.l == NULL)
			{
				free(ret);
				return NULL;
			}
			ret->val.l[0] = NULL;

			--(*data_len);
			++(*data);
			for (;;) {
				be_node **l;

				if (*data_len <= 0)
				{
					/* no closing 'e' */
					be_free(ret);
					return NULL;
				}
				if (**data == 'e')
					break;

				l = (be_node **) realloc(ret->val.l, (i + 2) * sizeof(*ret->val.l));
				if (l == NULL)
				{
					be_free(ret);
					return NULL;
				}
				ret->val.l = l;
				ret->val.l[i + 1] = NULL;
				ret->val.l[i] = _be_decode(data, data_len, depth + 1);
				if (ret->val.l[i] == NULL)
				{
					/* failed decode - kill decode */
#ifdef BE_DEBUG_DECODE 
			fprintf(stderr, "bencode::_be_decode() failed list decode - kill\n");
#endif
					be_free(ret);
					return NULL;
				}
				++i;
			}
			--(*data_len);
			++(*data);

			return ret;
		}

		/* dictionaries */
		case 'd': {
			unsigned int i = 0;
#ifdef BE_DEBUG_DECODE 
			fprintf(stderr, "bencode::_be_decode() found dictionary\n");
#endif

			ret = be_alloc(BE_DICT);
			if (ret == NULL)
				return NULL;

			/* the array always ends with an entry whose val is NULL, be_free()
			 * and the lookups rely on it */
			ret->val.d = (be_dict *) malloc(sizeof(*ret->val.d));
			if (ret->val.d == NULL)
			{
				free(ret);
				return NULL;
			}
			ret->val.d[0].key = NULL;
			ret->val.d[0].val = NULL;

			--(*data_len);
			++(*data);
			for (;;) {
				be_dict *d;
				char *key;
				be_node *val;

				if (*data_len <= 0)
				{
					/* no closing 'e' */
					be_free(ret);
					return NULL;
				}
				if (**data == 'e')
					break;

				d = (be_dict *) realloc(ret->val.d, (i + 2) * sizeof(*ret->val.d));
				if (d == NULL)
				{
					be_free(ret);
					return NULL;
				}
				ret->val.d = d;
				ret->val.d[i + 1].key = NULL;
				ret->val.d[i + 1].val = NULL;

				key = _be_decode_str(data, data_len);
				val = key ? _be_decode(data, data_len, depth + 1) : NULL;

				if (val == NULL)
				{
					/* failed decode - kill decode. Entry i stays the end of
					 * the array, so its key is freed here: be_free() stops
					 * at the first entry without a value. */
#ifdef BE_DEBUG_DECODE 
			fprintf(stderr, "bencode::_be_decode() failed dict decode - kill\n");
#endif
					_be_free_str(key);
					be_free(ret);
					return NULL;
				}
				ret->val.d[i].key = key;
				ret->val.d[i].val = val;
				++i;
			}
			--(*data_len);
			++(*data);

			return ret;
		}

		/* integers */
		case 'i': {
			long long value;
#ifdef BE_DEBUG_DECODE 
			fprintf(stderr, "bencode::_be_decode() found int\n");
#endif

			--(*data_len);
			++(*data);
			if (!_be_decode_int(data, data_len, &value) || *data_len <= 0 || **data != 'e')
			{
#ifdef BE_DEBUG_DECODE 
				fprintf(stderr, "bencode::_be_decode() reject bad int or data != e - kill\n");
#endif
				return NULL;
			}
			--(*data_len);
			++(*data);

			ret = be_alloc(BE_INT);
			if (ret)
				ret->val.i = value;
			return ret;
		}

		/* byte strings */
		case '0'...'9': {
			char *str;
#ifdef BE_DEBUG_DECODE 
			fprintf(stderr, "bencode::_be_decode() found string\n");
#endif

			str = _be_decode_str(data, data_len);
			if (str == NULL)
				return NULL;

			ret = be_alloc(BE_STR);
			if (ret == NULL)
			{
				_be_free_str(str);
				return NULL;
			}
			ret->val.s = str;
			return ret;
		}

		/* invalid */
		default:
#ifdef BE_DEBUG_DECODE 
			fprintf(stderr, "bencode::_be_decode() found invalid - kill\n");
#endif
			return NULL;
			break;
	}

	return ret;
}

be_node *be_decoden(const char *data, long long len)
{
	if (data == NULL || len <= 0)
		return NULL;

	return _be_decode(&data, &len, 0);
}

be_node *be_decode(const char *data)
{
	return be_decoden(data, strlen(data));
}

static inline void _be_free_str(char *str)
{
	if (str)
		free(str - sizeof(long long));
}
void be_free(be_node *node)
{
	if (node == NULL)
		return;

	switch (node->type) {
		case BE_STR:
			_be_free_str(node->val.s);
			break;

		case BE_INT:
			break;

		case BE_LIST: {
			unsigned int i;
			for (i = 0; node->val.l[i]; ++i)
				be_free(node->val.l[i]);
			free(node->val.l);
			break;
		}

		case BE_DICT: {
			unsigned int i;
			for (i = 0; node->val.d[i].val; ++i) {
				_be_free_str(node->val.d[i].key);
				be_free(node->val.d[i].val);
			}
			free(node->val.d);
			break;
		}
	}
	free(node);
}

#ifdef BE_DEBUG
#include <stdio.h>
#include <stdint.h>

static void _be_dump_indent(ssize_t indent)
{
	while (indent-- > 0)
		printf("    ");
}
static void _be_dump(be_node *node, ssize_t indent)
{
	size_t i;

	_be_dump_indent(indent);
	indent = abs(indent);

	switch (node->type) {
		case BE_STR:
			be_dump_str(node);
			//printf("str = %s (len = %lli)\n", node->val.s, be_str_len(node));
			break;

		case BE_INT:
			printf("int = %lli\n", node->val.i);
			break;

		case BE_LIST:
			puts("list [");

			for (i = 0; node->val.l[i]; ++i)
				_be_dump(node->val.l[i], indent + 1);

			_be_dump_indent(indent);
			puts("]");
			break;

		case BE_DICT:
			puts("dict {");

			for (i = 0; node->val.d[i].val; ++i) {
				_be_dump_indent(indent + 1);
				printf("%s => ", node->val.d[i].key);
				_be_dump(node->val.d[i].val, -(indent + 1));
			}

			_be_dump_indent(indent);
			puts("}");
			break;
	}
}
void be_dump(be_node *node)
{
	_be_dump(node, 0);
}

void be_dump_str(be_node *node)
{
	if (node->type != BE_STR)
	{
		printf("be_dump_str(): error not a string\n");
		return;
	}

	int len = be_str_len(node);
	int i = 0;
	printf("str[%d] = ", len);
	for(i = 0; i < len; i++)
	{
		/* sensible chars */
		if ((node->val.s[i] > 31) && (node->val.s[i] < 127))
		{
			printf("%c", node->val.s[i]);
		}
		else
		{
			printf("[%d]", node->val.s[i]);
		}
	}
	printf("\n");
}


#endif

/******************** New Functions added by drBob *************
 * Output bencode
 *
 */

int be_encode(be_node *node, char *str, int len)
{
	size_t i;
	int loc = 0;

	if (node == NULL)
		return 0;

	switch (node->type) {
		case BE_STR:
			bd_snprintf(str, len, "%lli:", be_str_len(node));
			loc += strlen(&(str[loc]));

			memcpy(&(str[loc]), node->val.s, be_str_len(node));
			loc += be_str_len(node);
			break;

		case BE_INT:
			bd_snprintf(str, len, "i%llie", node->val.i);
			loc += strlen(&(str[loc]));
			break;

		case BE_LIST:

			snprintf(str, len, "l");
			loc += 1;

			for (i = 0; node->val.l[i]; ++i)
			{
				loc += be_encode(node->val.l[i], &(str[loc]), len-loc);
			}

			snprintf(&(str[loc]), len - loc, "e");
			loc += 1;

			break;

		case BE_DICT:
			snprintf(str, len, "d");
			loc += 1;

			for (i = 0; node->val.d[i].val; ++i) {
				
				/* assumption that key must be ascii! */
				snprintf(&(str[loc]), len-loc, "%i:%s", 
						(int) strlen(node->val.d[i].key),
						node->val.d[i].key);
				loc += strlen(&(str[loc]));
				loc += be_encode(node->val.d[i].val, &(str[loc]), len-loc);
			}

			snprintf(&(str[loc]), len - loc, "e");
			loc += 1;

			break;
	}
	return loc;
}

/* hackish way to create nodes! */
be_node *be_create_dict()
{
	/* the array always ends with a NULL entry */
	be_node *n = be_alloc(BE_DICT);
	if(n == NULL)
		return NULL;

	n->val.d = (be_dict *) calloc(1, sizeof(*n->val.d));
	if(n->val.d == NULL)
	{
		free(n);
		return NULL;
	}
	return n;
}


be_node *be_create_list()
{
	/* the array always ends with a NULL entry */
	be_node *n = be_alloc(BE_LIST);
	if(n == NULL)
		return NULL;

	n->val.l = (be_node * *) calloc(1, sizeof(*n->val.l));
	if(n->val.l == NULL)
	{
		free(n);
		return NULL;
	}
	return n;
}

be_node *be_create_str(const char *str)
{
	
	/* must */
	be_node *n = NULL;
	int len = strlen(str);
	long long int sllen = len;
	char *_ret = (char *) malloc(sizeof(sllen) + len + 1);
	if(_ret == NULL)
	{
		fprintf(stderr, "(EE) bencode::be_create_str(): "
		                "ERROR. cannot allocate memory for %lu bytes.\n"
		        , len+1+sizeof(sllen) );
		return n;
	}
	char *ret = NULL;
	n = be_alloc(BE_STR);
	if(n == NULL)
	{
		free(_ret);
		return n;
	}

	memcpy(_ret, &sllen, sizeof(sllen));
	ret = _ret + sizeof(sllen);
	memcpy(ret, str, len);
	ret[len] = '\0';

	n->val.s = ret;
	
	return n;
}

be_node *be_create_str_wlen(const char *str, int len) /* not including \0 */
{
	
	/* must */
	be_node *n = NULL;
	long long int sllen = len;
	char *_ret = (char *) malloc(sizeof(sllen) + len + 1);
	if(_ret == NULL)
	{
		fprintf(stderr, "(EE) bencode::be_create_str_wlen(): "
		                "ERROR. cannot allocate memory for %lu bytes.\n"
		        , len+1+sizeof(sllen) );
		return n;
	}
	char *ret = NULL;
	n = be_alloc(BE_STR);
	if(n == NULL)
	{
		free(_ret);
		return n;
	}

	memcpy(_ret, &sllen, sizeof(sllen));
	ret = _ret + sizeof(sllen);
	memcpy(ret, str, len);
	ret[len] = '\0';

	n->val.s = ret;
	
	return n;
}

be_node *be_create_int(long long int num)
{
	/* must */
	be_node *n = be_alloc(BE_INT);
	if(n != NULL)
		n->val.i = num;
	return n;
}

int be_add_keypair(be_node *dict, const char *str, be_node *node)
{
	int i = 0;

	/* only if dict type */
	if (dict == NULL || node == NULL || dict->type != BE_DICT)
	{
		be_free(node);
		return 0;
	}	

	// get to end of dict.
	for(i = 0; dict->val.d[i].val; i++)
		;//Silent empty body for loop for clang

	//fprintf(stderr, "be_add_keypair() i = %d\n",i);

	/* realloc space */
        be_dict *entries = (be_dict *) realloc(dict->val.d, (i + 2) * sizeof(*dict->val.d));
	if(entries == NULL)
	{
		be_free(node);
		return 0;
	}
	dict->val.d = entries;

	/* stupid key storage system */
	int len = strlen(str);
	long long int sllen = len;
	char *_ret = (char *) malloc(sizeof(sllen) + len + 1);
	if(_ret == NULL)
	{
		fprintf(stderr, "(EE) bencode::be_create_str_wlen(): "
		                "ERROR. cannot allocate memory for %lu bytes.\n"
		        , len+1+sizeof(sllen) );
		be_free(node);
		return 0;
	}
	char *ret = NULL;

	//fprintf(stderr, "be_add_keypair() key len = %d\n",len);

	memcpy(_ret, &sllen, sizeof(sllen));
	ret = _ret + sizeof(sllen);
	memcpy(ret, str, len);
	ret[len] = '\0';

        dict->val.d[i].key = ret;
        dict->val.d[i].val = node;
	i++;
        dict->val.d[i].val = NULL;

	return 1;
}


int be_add_list(be_node *list, be_node *node)
{
	int i = 0;

	/* only if dict type */
	if (list == NULL || node == NULL || list->type != BE_LIST)
	{
		be_free(node);
		return 0;
	}	

	// get to end of dict.
	for(i = 0; list->val.l[i]; i++)
		;//Silent empty body for loop for clang

	/* realloc space */
        be_node **entries = (be_node **) realloc(list->val.l, (i + 2) * sizeof(*list->val.l));
	if(entries == NULL)
	{
		be_free(node);
		return 0;
	}
	list->val.l = entries;
        list->val.l[i] = node;
        ++i;
        list->val.l[i] = NULL;

	return 1;
}




