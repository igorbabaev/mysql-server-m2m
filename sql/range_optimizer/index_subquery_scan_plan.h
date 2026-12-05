#ifndef SQL_RANGE_OPTIMIZER_INDEX_SUBQUERY_SCAN_PLAN_H_
#define SQL_RANGE_OPTIMIZER_INDEX_SUBQUERY_SCAN_PLAN_H_

#include <assert.h>

#include "sql/mem_root_array.h"
class TABLE;
class RANGE_OPT_PARAM;
class INDEX_SCAN_INFO;
class AccessPath;

void make_index_subquery_scans_info_for_table(
			      TABLE *table,
                              RANGE_OPT_PARAM *param,
                              Mem_root_array<INDEX_SCAN_INFO *> &index_scans,
                              double cutoff_cost);

AccessPath *MakeIntersectionIndexSubqueryScan(RANGE_OPT_PARAM *param,
                                              INDEX_SCAN_INFO *idx_scan);

#endif  // SQL_RANGE_OPTIMIZER_INDEX_SUBQUERY_SCAN_PLAN_H_

