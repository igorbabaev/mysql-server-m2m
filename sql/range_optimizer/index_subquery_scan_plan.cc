#include "sql/range_optimizer/index_subquery_scan_plan.h"
#include "sql/range_optimizer/index_intersect_plan.h"

#include "sql/opt_costmodel.h"

#include "sql/key.h"            // rec_per_key_t
#include "sql/range_optimizer/range_opt_param.h"
#include "sql/item_subselect.h"
#include "sql/sql_optimizer.h"  // JOIN
#include "sql/join_optimizer/access_path.h"


class TABLE;

INDEX_SCAN_INFO *make_index_subquery_scan_info(
			RANGE_OPT_PARAM *param, Item_exists_subselect *subq,
                        Mem_root_array<INDEX_SCAN_INFO *> &index_scans,
                        double cutoff_cost) {
  INDEX_SCAN_INFO *idx_scan = 0;
  DBUG_TRACE;

  TABLE *table = param->table;
  Field *left_expr_field = ((Item_field *) (subq->left_expr->real_item()))->field;
  Query_expression *unit = subq->query_expr();
  if (!unit->is_optimized() &&
       unit->optimize(table->in_use,
                      /*materialize_destination=*/nullptr,
                      /*create_iterators=*/false,
		      /*finalize_access_paths=*/false)) {
     return nullptr;
  }
  ha_rows scan_keys = subq->query_expr()->first_query_block()->join->best_rowcount;

  double best_cost = cutoff_cost;
  uint best_keyno = MAX_KEY;
  Key_map usable_keys = subq->keys_usable_for_index_subquery_scan();
  table->possible_keys_for_subquery_scans.merge(usable_keys);

  for (uint keyno = 0; keyno < table->s->keys; keyno++) {
    if (!usable_keys.is_set(keyno)) continue;
    rec_per_key_t rec_per_key = table->key_info[keyno].records_per_key(0);
    double cost = table->file->index_only_read_time(keyno, rec_per_key) * scan_keys;
    if (cost >= best_cost)
      continue;
    best_cost = cost;
    best_keyno = keyno;
  }

  if (best_keyno == MAX_KEY)
    return nullptr;

  if (!(idx_scan = new (param->return_mem_root) INDEX_SCAN_INFO)) {
    return nullptr;
  }

  index_scans.push_back(idx_scan);

  idx_scan->scan_type = Index_scan_type::SUBQUERY_SCAN;
  idx_scan->idx = MAX_KEY;
  idx_scan->keynr = best_keyno;
  idx_scan->used_key_parts = 1;
  idx_scan->sel_root = nullptr;
  idx_scan->records = table->key_info[best_keyno].records_per_key(0) *
                      scan_keys;
  idx_scan->selectivity = (double) idx_scan->records /
                          param->table->file->stats.records;
  idx_scan->index_scan_cost = best_cost;
  idx_scan->mrr_flags = 0;
  idx_scan->subq = subq;

  bool redundant_subq =
    !(table->key_info[best_keyno].key_part[0].key_part_flag & HA_PART_KEY_SEG);
  bool subsumes;
  Item *sel_item = subq->query_expr()->first_query_block()->base_ref_items[0];
  (void) ref_lookup_subsumes_comparison(table->in_use, left_expr_field,
                                        sel_item, false, &subsumes);
  if (!subsumes) redundant_subq = false;
  if (redundant_subq) subq->set_as_maybe_redundant();

  return idx_scan;
}

void make_index_subquery_scans_info_for_table(
			      TABLE *table,
                              RANGE_OPT_PARAM *param,
                              Mem_root_array<INDEX_SCAN_INFO *> &index_scans,
                              double cutoff_cost) {
  Table_ref *tbl = table->pos_in_table_list;
  Query_block *query_block = tbl->query_block;
  for (Query_expression *unit = query_block->first_inner_query_expression();
       unit; unit = unit->next_query_expression()) {
    Item_subselect *subq = unit->item;
    if (!subq || !subq->can_be_used_for_index_subquery_scan()) continue;
    Item_in_subselect *in_subq = static_cast<Item_in_subselect *>(subq);
    if (in_subq->left_expr->real_item()->type() != Item::FIELD_ITEM) {
      subq->prohibit_usage_for_index_subquery_scan();
      continue;
    }
    (void) make_index_subquery_scan_info(
		param, static_cast<Item_exists_subselect *>(subq),
                index_scans, cutoff_cost);
  }
}

AccessPath *MakeIntersectionIndexSubqueryScan(RANGE_OPT_PARAM *param,
                                              INDEX_SCAN_INFO *idx_scan) {
  Index_lookup *ref;
  if (!(ref = new (param->return_mem_root) Index_lookup())) return nullptr;
  Item_exists_subselect *subq = idx_scan->subq;
  Query_expression *unit = subq->query_expr();
  TABLE *subq_table = unit->root_access_path()->materialize().param->table;
  TABLE *table = param->table;
  uint keyno = idx_scan->keynr;
  uint key_parts = idx_scan->used_key_parts;
  KEY_PART_INFO *key_parts_info = table->key_info[keyno].key_part;
  uint length = 0;
  for (uint part_no = 0; part_no < key_parts; part_no++) {
    length += key_parts_info[part_no].store_length;
  }
  if (init_ref(param->return_mem_root, key_parts, length,
               idx_scan->keynr, ref))
    return nullptr;

  uchar *cur_ref_buff = ref->key_buff;
  for (uint part_no = 0; part_no < key_parts; part_no++) {
    Field *sfld = subq_table->visible_field_ptr()[part_no];
    uint prefix_sz = key_parts_info[part_no].null_bit ? 1 : 0;
    Item_field *field_item = new (param->return_mem_root) Item_field(sfld);
    if (!field_item) return nullptr;
    field_item->table_name = sfld->table->alias;
    ref->items[part_no] = field_item;
    Field *tfld = key_parts_info[part_no].field;
    if (!(ref->key_copy[part_no] =
          new (param->return_mem_root) store_key(table->in_use, tfld,
	       cur_ref_buff + prefix_sz, nullptr,
               key_parts_info[part_no].store_length, ref->items[part_no]))) {
      return nullptr;
    }
    cur_ref_buff += key_parts_info[part_no].store_length;
  }

  unit->save_alt_root_access_path();

  AccessPath *path = new (param->return_mem_root) AccessPath;
  path->type = AccessPath::INDEX_SUBQUERY_SCAN;
  path->index_subquery_scan().child = unit->root_access_path();
  path->index_subquery_scan().table = table;
  path->index_subquery_scan().index = idx_scan->keynr;
  path->index_subquery_scan().num_used_key_parts = idx_scan->used_key_parts;
  path->index_subquery_scan().subq = subq;
  path->index_subquery_scan().ref = ref;
  path->index_subquery_scan().key_table = subq_table;
  return path;
}







