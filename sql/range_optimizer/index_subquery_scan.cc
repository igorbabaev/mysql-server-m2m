#include "sql/range_optimizer/index_subquery_scan.h"

#include "my_dbug.h"
#include "sql/table.h"
#include "sql/item_subselect.h"
#include "sql/sql_lex.h"
#include "sql/sql_executor.h"   // construct_lookup
#include "sql/iterators/ref_row_iterators.h"

bool IndexSubqueryScanIterator::Init() {
  m_need_next_key = true;
  m_key_record = m_key_table->record[0];
  empty_record(m_key_table);
  int error = m_key_table->file->ha_rnd_init(true);
  if (error) {
    (void)report_handler_error(m_key_table, error);
    return true;
  }
  if ((error = table()->file->ha_index_init(m_ref->key, false))) {
    (void)report_handler_error(table(), error);
    return true;
  }
  return m_key_source->Init();
}

int IndexSubqueryScanIterator::Read() {
  DBUG_TRACE;
  int error = 0;

  if (!m_need_next_key) {
    error = table()->file->ha_index_next_same(table()->record[0],
                                              m_ref->key_buff,
                                              m_ref->key_length);
    if (error) {
      if (error != HA_ERR_END_OF_FILE)
        return HandleError(error);
      m_need_next_key = true;
    }
  }

  while (m_need_next_key) {
    if ((error = m_key_table->file->ha_rnd_next(m_key_record)))
      return HandleError(error);
    if (m_examined_rows != nullptr) {
      ++*m_examined_rows;
    }

    if (construct_lookup(thd(), table(), m_ref)) {
      table()->set_no_row();
      return -1;
    }
    pair<uchar *, key_part_map> key_buff_and_map = FindKeyBufferAndMap(m_ref);
    error = table()->file->ha_index_read_map(
            table()->record[0], key_buff_and_map.first, key_buff_and_map.second,
            HA_READ_KEY_EXACT);
    if (error) {
      if (error != HA_ERR_KEY_NOT_FOUND)
        return HandleError(error);
      continue;
    }
    m_need_next_key = false;
  }

  return 0;
}

