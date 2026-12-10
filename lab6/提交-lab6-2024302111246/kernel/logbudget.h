#ifndef LAB6_LOGBUDGET_H
#define LAB6_LOGBUDGET_H
#include "course_sid.h"
#include "param.h"

/* 预留三个未固定槽位给位图、间接块和日志搬运使用。 */
#define LOG_PIN_CAP ((LAB6_BUF_SLOTS - 3 < LAB6_LOG_BLOCKS) ? (LAB6_BUF_SLOTS - 3) : LAB6_LOG_BLOCKS)
#define OP_MAX_BLOCKS ((LOG_PIN_CAP < MAXOPBLOCKS) ? LOG_PIN_CAP : MAXOPBLOCKS)
#endif
