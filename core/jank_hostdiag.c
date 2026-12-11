/* SPDX-License-Identifier: GPL-3.0-only */
/* The host-mode probe record (jank_hostdiag.h). */
#include "jank_hostdiag.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static const char *const STACK[] = {"unknown", "device", "host"};
static const char *const ROLE[] = {"other", "lpx", "dn2"};

void jhd_init(struct jhd *d)
{
    memset(d, 0, sizeof *d);
    d->version = JHD_VERSION;
    d->stack = JHD_STACK_UNKNOWN;
    d->dn2_pattern = 255u;
    d->dn2_tr = 255u;
    d->link_mode = 255u;
}

int jhd_valid(const void *p, size_t n) { return p && n == sizeof(struct jhd) && ((const uint8_t *)p)[0] == JHD_VERSION; }

/* appends what fits and keeps out a NUL-terminated string */
static void put(char *out, size_t cap, size_t *n, const char *fmt, ...)
{
    va_list ap;
    int r;
    if (*n + 1u >= cap)
        return;
    va_start(ap, fmt);
    r = vsnprintf(out + *n, cap - *n, fmt, ap);
    va_end(ap);
    if (r > 0)
        *n += (size_t)r < cap - *n ? (size_t)r : cap - *n - 1u;
}

/* the name, never past its field, with unprintable characters as '.'; "?" when empty */
static void clean_name(const struct jhd_dev *v, char out[JHD_NAME_MAX + 2])
{
    size_t i = 0;
    for (; i < sizeof v->name && v->name[i]; i++)
        out[i] = (v->name[i] >= 0x20 && v->name[i] < 0x7F) ? v->name[i] : '.';
    if (!i)
        out[i++] = '?';
    out[i] = 0;
}

static const char *step_name(uint8_t step)
{
    static const char *const NAME[] = {"none", "hostlib", "client", "client_task", "midi_task", "role", "radio", "bridge", "beat", "crash", "ui", "audio"};
    return step < sizeof NAME / sizeof NAME[0] ? NAME[step] : "?";
}

size_t jhd_format_failure(uint8_t step, int32_t err, char *out, size_t cap)
{
    size_t n = 0;
    if (!cap)
        return 0;
    out[0] = 0;
    if (step == JHD_STEP_NONE)
        put(out, cap, &n, "hostdiag_start=ok\n");
    else
        put(out, cap, &n, "hostdiag_start=failed:%s,err:%ld\n", step_name(step), (long)err);
    return n;
}

size_t jhd_format_trace(const struct jhd_mark *m, unsigned n, char *out, size_t cap)
{
    size_t len = 0;
    if (!cap)
        return 0;
    out[0] = 0;
    if (!n)
        return 0;
    if (n > JHD_TRACE_MAX)
        n = JHD_TRACE_MAX;
    put(out, cap, &len, "hostdiag_trace=");
    for (unsigned i = 0; i < n; i++)
        put(out, cap, &len, "%s%s:%lu/%lu", i ? "," : "", step_name(m[i].step), (unsigned long)m[i].free_b, (unsigned long)m[i].largest_b);
    put(out, cap, &len, "\n");
    return len;
}

size_t jhd_format(const struct jhd *d, char *out, size_t cap)
{
    size_t n = 0;
    if (!cap)
        return 0;
    out[0] = 0;
    put(out, cap, &n, "hostdiag_stack=%s\n", STACK[d->stack <= JHD_STACK_HOST ? d->stack : 0]);
    /* the DAC's line near the top: the whole record is longer than a control reply (2040 bytes), whose end is cut */
    put(out, cap, &n, "hostdiag_dac=under:%lu,at:", (unsigned long)d->dac_under);
    for (unsigned i = 0; i < d->dac_under_n && i < JHD_DAC_UNDERS; i++)
        put(out, cap, &n, i ? "/%lu" : "%lu", (unsigned long)d->dac_under_ms[i]);
    put(out, cap, &n, ",drop:%lu,insert:%lu,overrun:%lu,i2c_err:%lu,i2s_err:%lu\n", (unsigned long)d->dac_drop, (unsigned long)d->dac_insert,
        (unsigned long)d->dac_overrun, (unsigned long)d->dac_i2c_err, (unsigned long)d->dac_i2s_err);
    put(out, cap, &n, "hostdiag_lib=%s\n", d->lib_up ? "up" : "down");
    put(out, cap, &n, "hostdiag_libdevs=%u\n", d->lib_devs);
    /* HPRT (the DWC2 host port register): bit 0 device connected, bit 2 port enabled, bits 10-11 line state (0 SE0, 1 J, 2 K), bit 12 powered,
     * bits 17-18 speed (0 high, 1 full, 2 low). The line state says whether anything pulls D+ / D- at all, with no library in between. */
    put(out, cap, &n, "hostdiag_port=hprt:0x%08lx,conn:%lu,ena:%lu,lnsts:%lu,pwr:%lu,spd:%lu\n", (unsigned long)d->hprt, (unsigned long)(d->hprt & 1u),
        (unsigned long)((d->hprt >> 2) & 1u), (unsigned long)((d->hprt >> 10) & 3u), (unsigned long)((d->hprt >> 12) & 1u),
        (unsigned long)((d->hprt >> 17) & 3u));
    /* the enumeration rule (jank_hostfilter.h): a hub came, devices left alone (and the last one's IDs), the learned list ('-' when empty) */
    put(out, cap, &n, "hostdiag_filter=hub:%u,skipped:%lu,last:%04X:%04X,learned:", d->filter.hub_seen, (unsigned long)d->filter.skipped,
        d->filter.skip_vid, d->filter.skip_pid);
    for (unsigned i = 0; i < d->filter.deny.n && i < JHF_MAX; i++)
        put(out, cap, &n, "%s%04X:%04X", i ? "+" : "", d->filter.deny.id[i].vid, d->filter.deny.id[i].pid);
    put(out, cap, &n, "%s\n", d->filter.deny.n ? "" : "-");
    put(out, cap, &n, "hostdiag_events=new:%lu,gone:%lu,add:%lu\n", (unsigned long)d->new_dev, (unsigned long)d->gone_dev, (unsigned long)d->add_calls);
    put(out, cap, &n, "hostdiag_lp=lpx:%u,dn2:%u,programmer:%lu,acked:%lu,setup:%lu,mode:%s,reentered:%u,lights:%lu,pads:%lu,dn2msgs:%lu\n", d->lpx_up,
        d->dn2_up, (unsigned long)d->programmer_sent, (unsigned long)d->programmer_acked, (unsigned long)d->setup_sent,
        d->lp_mode == 2u ? "programmer" : d->lp_mode == 1u ? "live" : "unknown", d->lp_reentered, (unsigned long)d->lights_sent, (unsigned long)d->pads,
        (unsigned long)d->dn2_msgs);
    {
        static const char *const live[] = {"down", "asking", "live", "remote_off", "no_live"};
        put(out, cap, &n, "hostdiag_live=state:%s,play:%u,asked:%lu,replies:%lu,plays:%lu,selects:%lu,pushes:%lu,notes:%lu,dropped:%lu,reads:%lu,msgs:%lu,msgs_sent:%lu,msg_ok:%u\n",
            d->live_state < sizeof live / sizeof live[0] ? live[d->live_state] : "?", d->live_play, (unsigned long)d->live_asked, (unsigned long)d->live_replies,
            (unsigned long)d->live_plays, (unsigned long)d->live_selects, (unsigned long)d->live_pushes, (unsigned long)d->live_notes,
            (unsigned long)d->live_dropped, (unsigned long)d->live_reads, (unsigned long)d->live_msgs, (unsigned long)d->live_msgs_sent, d->live_msg_ok);
    }
    put(out, cap, &n, "hostdiag_pushlag=n:%lu,age_mean_us:%lu,age_max_us:%lu,gap_max_us:%lu,gap_over50:%lu,dn2_waited:%lu\n", (unsigned long)d->push_age_n,
        (unsigned long)(d->push_age_n ? d->push_age_sum_us / d->push_age_n : 0u), (unsigned long)d->push_age_max_us, (unsigned long)d->push_gap_max_us,
        (unsigned long)d->push_gap_over50, (unsigned long)d->dn2_waited);
    put(out, cap, &n, "hostdiag_scale=dn2:%u,root:%d,reads:%lu,sets:%lu,read_ok:%u,set_ok:%u\n", d->dn2_scale, d->dn2_root_known ? (int)d->dn2_root : -1,
        (unsigned long)d->live_scale_reads, (unsigned long)d->live_scale_sets, d->scale_ok, d->scale_set_ok);
    put(out, cap, &n, "hostdiag_steps=edits:%lu,reads:%lu,busy:%lu,refused:%lu,mixreads:%lu,mixsets:%lu\n", (unsigned long)d->live_edits, (unsigned long)d->live_pagereads,
        (unsigned long)d->live_step_busy, (unsigned long)d->live_step_refused, (unsigned long)d->live_mixer_reads, (unsigned long)d->live_mixer_sets);
    /* the Session page (short: `diag` has 2040 bytes in all): PATTERNS reads, PATTERN requests, both not refused (reads/cue), the playing pattern (-1: none read) */
    put(out, cap, &n, "hostdiag_rt=start:%lu,stop:%lu,due:%lu,clock:%lu,gated_start:%lu,gated_stop:%lu\n", (unsigned long)d->rt_start, (unsigned long)d->rt_stop,
        (unsigned long)d->rt_stop_due, (unsigned long)d->rt_clock, (unsigned long)d->rt_gated_start, (unsigned long)d->rt_gated_stop);
    put(out, cap, &n, "hostdiag_pat=reads:%lu,cues:%lu,ok:%u/%u,playing:%d\n", (unsigned long)d->live_pat_reads, (unsigned long)d->live_pat_cues, d->pat_reads_ok,
        d->pat_cue_ok, d->dn2_pattern < 128u ? (int)d->dn2_pattern : -1);
    /* the live-control request rate: requests in all and by class, the Digitone's answers by status, no answers, requests a second (last full second, peak, mean of 10 s x10) */
    {
        unsigned long all = 0;
        for (unsigned i = 0; i < 8u; i++)
            all += d->rate_cls[i];
        put(out, cap, &n, "hostdiag_rate=req:%lu,live:%lu,steps:%lu,mix:%lu,scale:%lu,pats:%lu,pat:%lu,wr:%lu,oth:%lu,st0:%lu,st2:%lu,st4:%lu,st5:%lu,sto:%lu,none:%lu,sec:%u,peak:%u,avg10x10:%u\n",
            all, (unsigned long)d->rate_cls[0], (unsigned long)d->rate_cls[1], (unsigned long)d->rate_cls[2], (unsigned long)d->rate_cls[3], (unsigned long)d->rate_cls[4],
            (unsigned long)d->rate_cls[5], (unsigned long)d->rate_cls[6], (unsigned long)d->rate_cls[7], (unsigned long)d->rate_st[0], (unsigned long)d->rate_st[1],
            (unsigned long)d->rate_st[2], (unsigned long)d->rate_st[3], (unsigned long)d->rate_st[4], (unsigned long)d->rate_tmo, d->rate_last, d->rate_peak, d->rate_10x10);
    }
    /* stage 8: TRANSPORT sent / not refused / the Digitone's state (-1 none read), peers (1: Link leads), the Digitone's keys followed, CHAIN sent / not refused */
    put(out, cap, &n, "hostdiag_tr=sent:%lu,ok:%u,dn2:%d,peers:%u,follows:%lu,chains:%lu,chain_ok:%u,tstop:%lu\n", (unsigned long)d->tr_sent, d->tr_ok,
        d->dn2_tr <= 2u ? (int)d->dn2_tr : -1, d->tr_peers, (unsigned long)d->tr_follows, (unsigned long)d->chain_sent, d->chain_ok, (unsigned long)d->tr_stop_follows);
    /* stage 9: the JANK page open / its reason, page and bits not refused, keys taken, pages sent, LINK MODE sent (-1 not yet), requests acted on, CANCELs, and the
     * Digitone's own pages received / keys lost */
    put(out, cap, &n, "hostdiag_menu=open:%u/%u,ok:%u/%u,keys:%lu,pages:%lu,link:%d,reqs:%lu,cancels:%lu,dn2:%lu/%lu\n", d->menu_open, d->menu_why, d->menu_ok,
        d->menu_align, (unsigned long)d->menu_keys, (unsigned long)d->menu_pages, d->link_mode <= 1u ? (int)d->link_mode : -1, (unsigned long)d->link_reqs,
        (unsigned long)d->link_cancels, (unsigned long)d->dn2_pages, (unsigned long)d->dn2_keys_lost);
    put(out, cap, &n, "hostdiag_dn2live=proto:%u,push:%u,lease:%u,made:%lu,sent:%lu,lost:%lu,dropped:%lu,pushmsgs:%lu,ignored:%lu,last_ignored_len:%u\n",
        d->dn2_proto, d->dn2_push, d->dn2_lease, (unsigned long)d->dn2_made, (unsigned long)d->dn2_sent, (unsigned long)d->dn2_lost,
        (unsigned long)d->dn2_dropped, (unsigned long)d->dn2_pushmsgs, (unsigned long)d->live_ignored, d->live_ign_len);
    put(out, cap, &n, "hostdiag_mem=heap:%u,heap_min:%u,largest:%lu,client_stack_free:%u,fail_dma:%lu/%lu/%u\n", d->heap_kb, d->heap_min_kb,
        (unsigned long)d->heap_big_b, d->client_stack_free, (unsigned long)d->fail_dma_free, (unsigned long)d->fail_dma_big, d->fail_aligned);
    put(out, cap, &n, "hostdiag_uac=step:%u,err:%ld,seen:%u,fits:%u,lps:%u,hub:%u\n", d->uac_step, (long)d->uac_err, d->uac_seen, d->uac_fits, d->uac_lps, d->uac_hub);
    put(out, cap, &n, "hostdiag_uacparse=cfglen:%u,alts:%u,uac2:%u,mps:%u,ch:%u,sub:%u,rates:%u,rate0:%lu,clock:%u\n", d->uac_cfglen, d->uac_alts, d->uac_uac2, d->uac_mps,
        d->uac_ch, d->uac_sub, d->uac_nrates, (unsigned long)d->uac_rate0, d->uac_clock);
    put(out, cap, &n, "hostdiag_uacrange=err:%ld,got:%u,assumed:%u,raw:%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X\n", (long)d->uac_rng_err, d->uac_rng_got, d->uac_assumed,
        d->uac_rng[0], d->uac_rng[1], d->uac_rng[2], d->uac_rng[3], d->uac_rng[4], d->uac_rng[5], d->uac_rng[6], d->uac_rng[7], d->uac_rng[8], d->uac_rng[9],
        d->uac_rng[10], d->uac_rng[11], d->uac_rng[12], d->uac_rng[13]);
    put(out, cap, &n, "hostdiag_uacpeak=peak:%u,nz:%lu,raw:%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X\n", d->uac_peak, (unsigned long)d->uac_nz_packets,
        d->uac_raw[0], d->uac_raw[1], d->uac_raw[2], d->uac_raw[3], d->uac_raw[4], d->uac_raw[5], d->uac_raw[6], d->uac_raw[7], d->uac_raw[8], d->uac_raw[9],
        d->uac_raw[10], d->uac_raw[11], d->uac_raw[12], d->uac_raw[13], d->uac_raw[14], d->uac_raw[15]);
    put(out, cap, &n, "hostdiag_uacring=open:%u,src:%u,stream:%u,packets:%lu,overflows:%lu,resets:%lu\n", d->uac_t_open, d->uac_t_src, d->uac_t_stream, (unsigned long)d->uac_t_packets,
        (unsigned long)d->uac_t_overflows, (unsigned long)d->uac_t_resets);
    for (unsigned i = 0; i < JHD_DEVS; i++) {
        const struct jhd_dev *v = &d->dev[i];
        char name[JHD_NAME_MAX + 2];
        if (!v->used)
            continue;
        clean_name(v, name);
        put(out, cap, &n, "hostdiag_dev%u=%s,%04X:%04X,role:%s,ifs:%u,use:%u,out:0x%02X,in:0x%02X,mps:%u/%u,eps:%u,clamp:%u,claim:%ld,where:%u,", i, name, v->vid,
            v->pid, ROLE[v->role < 3u ? v->role : 0], v->ifs, v->itf_index, v->out_ep, v->in_ep, v->out_mps, v->in_mps, v->neps, v->clamped,
            (long)v->claim_err, v->claim_where);
        put(out, cap, &n, "in_pkts:%lu,in_err:%lu,in_status:%u,out_done:%lu,out_fail:%lu,last:%02X %02X %02X %02X\n", (unsigned long)v->in_packets,
            (unsigned long)v->in_errors, v->in_last_status, (unsigned long)v->out_done, (unsigned long)v->out_fail, v->in_last[0], v->in_last[1],
            v->in_last[2], v->in_last[3]);
    }
    return n;
}

/* a push reached jank `age_us` after the Digitone's last clock tick (0: no clock running) and `gap_us` after the previous push (0: the first) */
void jhd_push_lag(struct jhd *d, uint32_t age_us, uint32_t gap_us)
{
    if (age_us) {
        d->push_age_n++;
        d->push_age_sum_us += age_us > 1000000u ? 1000000u : age_us;
        if (age_us > d->push_age_max_us)
            d->push_age_max_us = age_us;
    }
    if (gap_us && age_us) {            /* (a pause with the clock stopped is not a stall) */
        if (gap_us > d->push_gap_max_us)
            d->push_gap_max_us = gap_us;
        d->push_gap_over50 += gap_us > 50000u;
    }
}

void jhd_dac_under(struct jhd *d, uint32_t ms)
{
    d->dac_under++;
    if (d->dac_under_n < JHD_DAC_UNDERS) {
        d->dac_under_ms[d->dac_under_n++] = ms;
        return;
    }
    memmove(d->dac_under_ms, d->dac_under_ms + 1, (JHD_DAC_UNDERS - 1u) * sizeof d->dac_under_ms[0]);   /* the oldest goes */
    d->dac_under_ms[JHD_DAC_UNDERS - 1u] = ms;
}
