from pathlib import Path
import re, sys
root=Path(sys.argv[1]); base=Path(__file__).resolve().parent
p=root/'src/port/libretro/nj_port_libretro.c'
s=p.read_text(encoding='utf-8')
def replace(a,b):
    global s
    if s.count(a)!=1: raise RuntimeError(f'Expected one anchor, got {s.count(a)}: {a[:100]}')
    s=s.replace(a,b,1)
replace('static void lr_serve_state_request(nj_lr *s)\n{',
'''static int lr_request_state(nj_lr *s, int kind, const void *input,
                            nj_size input_size, nj_u1 **out, nj_size *out_size);
#include "brick_menu.inc"
static void lr_serve_state_request(nj_lr *s)
{''')
replace('if (kind == LR_REQ_SAVE) rc = lr_pack_state(s, &blob, &size);\n    else {',
'''if (kind == LR_REQ_SAVE) rc = lr_pack_state(s, &blob, &size);
    else if (kind == BR_REQ) rc = br_worker(s, blob, size);
    else {''')
replace('    const char *save = lr_save_directory(s);',
'''    const char *save = getenv("BRICK_NANO_GAME_DIR");
    if (save && *save) snprintf(s->stem, sizeof s->stem, "rms");
    else save = lr_save_directory(s);''')
replace('    s->state_bound = 0;\n    s->game_path[0]', '    s->state_bound = 0;\n    br_reset();\n    s->game_path[0]')
replace('    s->phase = LR_PHASE_STOP;\n    s->out_w = 240;', '    br_reset();\n    s->phase = LR_PHASE_STOP;\n    s->out_w = 240;')
replace('info->library_name     = "nano_j2me";','info->library_name     = "BRICK-PRO-NANO-J2ME";')
replace('info->library_version  = NJ_VERSION_STRING;', 'info->library_version  = "0.1.1 / nano " NJ_VERSION_STRING;')
replace('info->geometry.max_width    = (unsigned)w;\n    info->geometry.max_height   = (unsigned)h;', 'info->geometry.max_width    = (unsigned)(w>BR_W?w:BR_W);\n    info->geometry.max_height   = (unsigned)(h>BR_H?h:BR_H);')
replace('    int video_ready, shutdown;', '    int video_ready, shutdown;\n    unsigned br_real_frames=0;')
replace('    if (s->poll_cb) s->poll_cb();\n    lr_read_joypad(s);','    if (s->poll_cb) s->poll_cb();\n    if (br_frame(s)) return;\n    lr_read_joypad(s);')
replace('        lr_advance_clock(s, delta);\n        scaled = delta *', 
'''        br_real_frames=(unsigned)(delta*LR_AUDIO_RATE/1000000ull);
        if(br_real_frames>LR_MAX_FRAMES_PER_RUN)br_real_frames=LR_MAX_FRAMES_PER_RUN;
        delta=delta*br_speed()/100u;
        lr_advance_clock(s, delta);
        scaled = delta *''')
replace('    lr_audio_drain(s, s->mix, (int)s->run_frames);','''    lr_audio_drain(s, s->mix, (int)s->run_frames);
    /* Non-normal speed uses virtual time; keep frontend audio pacing real
     * and silent rather than push too many/too few PCM frames. */
    if(br_speed()!=100){s->run_frames=br_real_frames;memset(s->mix,0,s->run_frames*2*sizeof(int16_t));}''')
replace('    if (lr_load(info, 0)) {\n        lr_publish_memory_maps(s);\n        return true;', 
'''    if (lr_load(info, 0)) {
        br_table_load(s);
        lr_publish_memory_maps(s);
        return true;''')
replace('            lr_publish_memory_maps(s);\n            return true;', '            br_table_load(s);\n            lr_publish_memory_maps(s);\n            return true;')
replace('    (void)lr_load(&info, 1);','    if(lr_load(&info, 1))br_table_load(s);')
replace('    lr_publish_memory_maps(s);\n    return true;\n}\n\nRETRO_API void retro_cheat_reset', '    lr_publish_memory_maps(s);\n    br.trusted=0;br.history=1;br.history_stage=0;\n    return true;\n}\n\nRETRO_API void retro_cheat_reset')
p.write_text(s,encoding='utf-8',newline='\n')
for name in ('brick_menu.inc','brick_font.h'):
    (p.parent/name).write_bytes((base/name).read_bytes())
print("BRICK port patch applied successfully")
