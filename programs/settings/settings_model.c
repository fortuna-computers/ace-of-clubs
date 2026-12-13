#include "settings_model.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

void sm_init(sm_model *m, const sm_ops *ops, sm_key *keys, int n)
{
    m->ops = ops;
    m->keys = keys;
    m->n = n;
}

int sm_find(const sm_model *m, const char *section, const char *key)
{
    for (int i = 0; i < m->n; i++)
        if (strcmp(m->keys[i].section, section) == 0 && strcmp(m->keys[i].key, key) == 0)
            return i;
    return -1;
}

static void copy(char *dst, const char *src)
{
    snprintf(dst, SM_VALUE_MAX, "%s", src);
}

int sm_load(sm_model *m, int *failed)
{
    for (int i = 0; i < m->n; i++) {
        sm_key *k = &m->keys[i];
        int has = m->ops->has(k->section, k->key);
        if (has < 0 || (has > 0 && m->ops->get(k->section, k->key, k->loaded, sizeof k->loaded) < 0)) {
            if (failed != NULL)
                *failed = i;
            return -1;
        }
        k->loaded_set = has > 0;
        if (!k->loaded_set)
            k->loaded[0] = '\0';
        k->pending_set = k->loaded_set;
        copy(k->pending, k->loaded);
        k->written = false;
    }
    return 0;
}

const char *sm_get(const sm_model *m, int i)
{
    return m->keys[i].pending_set ? m->keys[i].pending : NULL;
}

const char *sm_loaded(const sm_model *m, int i)
{
    return m->keys[i].loaded_set ? m->keys[i].loaded : NULL;
}

void sm_set(sm_model *m, int i, const char *value)
{
    sm_key *k = &m->keys[i];
    k->pending_set = value != NULL;
    copy(k->pending, value != NULL ? value : "");
}

bool sm_key_dirty(const sm_model *m, int i)
{
    const sm_key *k = &m->keys[i];
    if (k->pending_set != k->loaded_set)
        return true;
    return k->pending_set && strcmp(k->pending, k->loaded) != 0;
}

bool sm_dirty(const sm_model *m)
{
    for (int i = 0; i < m->n; i++)
        if (sm_key_dirty(m, i))
            return true;
    return false;
}

int sm_apply(sm_model *m, int *failed)
{
    for (int i = 0; i < m->n; i++)
        m->keys[i].written = false;
    for (int i = 0; i < m->n; i++) {
        sm_key *k = &m->keys[i];
        if (!sm_key_dirty(m, i))
            continue;
        int r = k->pending_set ? m->ops->set(k->section, k->key, k->pending)
                               : m->ops->unset(k->section, k->key);
        if (r < 0) {
            if (failed != NULL)
                *failed = i;
            return -1;
        }
        k->written = true;
        k->prev_set = k->loaded_set;
        copy(k->prev, k->loaded);
        k->loaded_set = k->pending_set;
        copy(k->loaded, k->pending);
    }
    return 0;
}

void sm_revert(sm_model *m)
{
    for (int i = 0; i < m->n; i++) {
        sm_key *k = &m->keys[i];
        k->pending_set = k->loaded_set;
        copy(k->pending, k->loaded);
    }
}

int sm_restore(sm_model *m, int *failed)
{
    for (int i = 0; i < m->n; i++) {
        if (m->ops->unset(m->keys[i].section, m->keys[i].key) < 0) {
            if (failed != NULL)
                *failed = i;
            return -1;
        }
    }
    return sm_load(m, failed);
}
