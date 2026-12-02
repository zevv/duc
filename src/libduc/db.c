#include "config.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "duc.h"
#include "db.h"
#include "buffer.h"
#include "private.h"

#define MAGIC_LEN 64



/* 
 * Store report. Add the report index to the 'duc_index_reports' key if not
 * previously indexed 
 */

duc_errno db_write_report(duc *duc, const struct duc_index_report *report)
{
	size_t tmpl;
	char *tmp = db_get(duc->db, report->path, strlen(report->path), &tmpl);

	//printf("writing report, ->topn_cnt = %d, ->topn_cnt_max = %d\n",report->topn_cnt, report->topn_cnt_max);
	if(tmp == NULL) {
		char *tmp = db_get(duc->db, DB_KEY_REPORTS, strlen(DB_KEY_REPORTS), &tmpl);
		if(tmp) {
			tmp = duc_realloc(tmp, tmpl + sizeof(report->path));
			memcpy(tmp + tmpl, report->path, sizeof(report->path));
			db_put(duc->db, DB_KEY_REPORTS, strlen(DB_KEY_REPORTS), tmp, tmpl + sizeof(report->path));
		} else {
			db_put(duc->db, DB_KEY_REPORTS, strlen(DB_KEY_REPORTS), report->path, sizeof(report->path));
		}
		
		/* write histogram */
		tmp = db_get(duc->db, "duc_index_histograms", 20, &tmpl);
		if (tmp) {
			tmp = duc_realloc(tmp, tmpl + sizeof(report->histogram));
			memcpy(tmp + tmpl, report->histogram, sizeof(report->histogram));
			db_put(duc->db, "duc_index_histograms", 20, tmp, 
			       tmpl + sizeof(report->histogram));
		} else {
			db_put(duc->db, "duc_index_histograms", 20, report->histogram, 
			       sizeof(report->histogram));
		}

		/* write topn array, FIXME to really work... */
		char str[] = "duc_index_topn_info";
		int str_len = sizeof(str);
		tmp = db_get(duc->db, str, str_len , &tmpl);
		if (tmp) {
			tmp = duc_realloc(tmp, tmpl + sizeof(report->topn_array));
			memcpy(tmp + tmpl, report->topn_array, sizeof(report->topn_array));
			db_put(duc->db, str, str_len, tmp, 
			       tmpl + sizeof(report->topn_array));
		} else {
			db_put(duc->db, str, str_len, report->topn_array, 
			       sizeof(report->topn_array));
		}

	} else {
		free(tmp);
	}

	struct buffer *b = buffer_new(NULL, 0);

	buffer_put_index_report(b, report);
	db_put(duc->db, report->path, strlen(report->path), b->data, b->len);
	buffer_free(b);

	return 0;
}


struct duc_index_report *db_read_report(duc *duc, const char *path)
{
	struct duc_index_report *report;
	size_t vall;

	char *val = db_get(duc->db, path, strlen(path), &vall);
	if(val == NULL) {
		duc->err = DUC_E_PATH_NOT_FOUND;
		return NULL;
	}

	struct buffer *b = buffer_new(val, vall);

	report = duc_malloc0(sizeof *report);
	int r = buffer_get_index_report(b, report);
	buffer_free(b);

	if(r != 0) {
		free(report);
		duc->err = DUC_E_DB_CORRUPT;
		return NULL;
	}

	return report;
}

/*
 * The header at the start of the file of each backend that stores one
 * file. Leveldb stores a directory.
 */

static const uint8_t kyotocabinet_header[] = {
	0x4b, 0x43, 0x0a, 0x00, 0x10, 0x0e, 0x06, 0xb4,
	0x31, 0x08, 0x0a, 0x04, 0x00, 0x00, 0x00, 0x00,
};

static const uint8_t lmdb_header[] = {
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00,
	0xde, 0xc0, 0xef, 0xbe, 0x01, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static const struct {
	const char *type;
	size_t len;
	const uint8_t *bytes;
} db_headers[] = {
	{ "kyotocabinet", sizeof kyotocabinet_header, kyotocabinet_header },
	{ "tokyocabinet", 13, (const uint8_t *)"ToKyO CaBiNeT" },
	{ "tkrzw",         8, (const uint8_t *)"TkrzwHDB" },
	{ "sqlite3",      15, (const uint8_t *)"SQLite format 3" },
	{ "lmdb",         sizeof lmdb_header, lmdb_header },
};


/*
 * Return the backend that wrote the database at path_db: the name that
 * --with-db-backend takes, or "unknown". A file that holds only part of a
 * header is "unknown".
 */

const char *duc_db_type_check(const char *path_db)
{
	struct stat sb;
	if(stat(path_db, &sb) != 0) return "unknown";
	if(S_ISDIR(sb.st_mode)) return "leveldb";
	if(!S_ISREG(sb.st_mode)) return "unknown";

	FILE *f = fopen(path_db, "rb");
	if(f == NULL) return "unknown";

	uint8_t buf[MAGIC_LEN];
	size_t len = fread(buf, 1, sizeof buf, f);
	fclose(f);

	size_t i;
	for(i=0; i<sizeof(db_headers)/sizeof(db_headers[0]); i++) {
		size_t n = db_headers[i].len;
		if(len >= n && memcmp(buf, db_headers[i].bytes, n) == 0) {
			return db_headers[i].type;
		}
	}
	return "unknown";
}

/*
 * End
 */

