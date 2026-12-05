#ifndef SQL_RANGE_OPTIMIZER_INDEX_SUBQUERY_SCAN_H_
#define SQL_RANGE_OPTIMIZER_INDEX_SUBQUERY_SCAN_H_

#include "my_alloc.h"      // unique_ptr_destroy_only
#include "my_base.h"       // ha_rows
#include "sql/iterators/row_iterator.h"

class THD;
class MEM_ROOT;
class TABLE;
class Index_lookup;
class Item_exists_subselect;

class IndexSubqueryScanIterator final : public TableRowIterator {
 public:

  bool Init() override;
  int Read() override;

  IndexSubqueryScanIterator(THD *thd,
                            unique_ptr_destroy_only<RowIterator> key_source,
                            TABLE *table, uint index,
                            Index_lookup *ref, Item_exists_subselect *subq,
                            TABLE *key_table,
                            double expected_rows, ha_rows *examined_rows)
      : TableRowIterator(thd, table),
        m_index(index),
        m_key_source(std::move(key_source)),
        m_key_table(key_table),
        m_ref(ref),
        m_subq(subq),
        m_expected_rows(expected_rows),
        m_examined_rows(examined_rows),
        m_need_next_key(0),
        m_key_record(nullptr) {}
    ~IndexSubqueryScanIterator() override {}

  uint m_index;

 private:
  unique_ptr_destroy_only<RowIterator> m_key_source;
  TABLE *m_key_table;
  Index_lookup *const m_ref;
  Item_exists_subselect const *m_subq;
  const double m_expected_rows;
  ha_rows *const m_examined_rows;

  bool m_need_next_key;
  //  bool m_first_key;
  uchar *m_key_record;
};

#endif  // SQL_RANGE_OPTIMIZER_INDEX_SUBQUERY_SCAN_H_
