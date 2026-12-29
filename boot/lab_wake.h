// Active listening for "Computer" inside the renderer. Include after lab_voice.h.
//
// Passive is the default. The user switches active listening on with a tap,
// teaches the word once (three samples, only features are kept, see
// lab_settings.h) and ends the mode with one tap. While active the microphone stays
// open and audio is examined locally only. After the word, just the following
// instruction is cut out as a WAV clip for the existing transcription path.
// During the request and during spoken replies the microphone is closed.
// Lock, program start, recovery and errors end the mode and wipe the audio.
#include "../audio/wake.h"
enum { WAKE_OFF, WAKE_LISTEN, WAKE_HOLD, WAKE_TEACH };
enum { NOTE_NONE, NOTE_HEARD, NOTE_NO_COMMAND, NOTE_LEARNED, NOTE_BAD_SAMPLE };
enum { WAKE_GUARD=300, TEACH_LIMIT=30000 };
void lab_answer(const char *text);
static struct kws listener;
static float wake_score=-1;
static int wake_mode,wake_note,wake_replies,wake_levels[BARS];
// Stream positions in 48 kHz frames since the microphone opened:
// wake_base is samples[0], wake_fed the next frame for the detector,
// wake_origin the frame where the detector's own count started.
static long wake_base,wake_fed,wake_origin,wake_resume_at,wake_since,wake_redraw;
// M11: explicit teaching from the settings ends with the microphone closed.
// The word taught before survives until the new one is complete.
static int teach_only,teach_learned,words_held;
static __typeof__(kws_words) words_kept;
static void words_copy(void *to,const void *from){
    for(usize i=0;i<sizeof kws_words;i++)((volatile char*)to)[i]=((const char*)from)[i];
}
static void teach_keep(void){
    words_held=kws_words.count==KWS_TEMPLATES;
    if(words_held)words_copy(&words_kept,&kws_words);
    kws_forget();
}
static void teach_end(int learned){
    if(!learned){
        kws_forget();
        if(words_held)words_copy(&kws_words,&words_kept);
    }
    for(usize i=0;i<sizeof words_kept;i++)((volatile char*)&words_kept)[i]=0;
    words_held=0;teach_learned=learned;
}
// 1 if the last teaching was completed.
int lab_wake_learned(void){return teach_learned;}
static void wake_detector(void){
    kws_reset(&listener,wake_mode==WAKE_TEACH);
    wake_origin=wake_fed;
}
static int wake_open(void){
    wake_base=wake_fed=0;
    wake_detector();
    for(int i=0;i<BARS;i++)wake_levels[i]=4;
    capture_stream=1;
    wake_since=wake_redraw=PCM_CLOCK;
    return capture_open();
}
// Close the microphone and wipe the buffer. Returns 0 if a mixer value
// could not be restored.
static int wake_close(void){
    int restored=capture_close();
    capture_stream=0;
    voice_wipe();
    wake_base=wake_fed=wake_origin=0;
    kws_reset(&listener,0);
    return restored;
}
int lab_wake_on(void){return wake_mode==WAKE_LISTEN || wake_mode==WAKE_HOLD;}
int lab_wake_busy(void){return wake_mode==WAKE_LISTEN || wake_mode==WAKE_TEACH;}
int lab_wake_fd(void){return lab_wake_busy()?cap.fd:-1;}
// Meter and transitions redraw themselves. Live views still need their tick.
// 2.29: an answer that stays on the shell does not change, no redraw either.
int lab_wake_static(void){return lab_wake_busy() && !view_on && (shell_enabled || !answer_text[0]) && pad_count<0 && !lab_clock_visible();}
int lab_wake_trained(void){return kws_words.count==KWS_TEMPLATES;}
// For boot/lab_settings.h: the complete word as bytes, never a partial one.
_Static_assert(sizeof kws_words==17304,"SETTINGS_WORD, and a new name for the file");
int lab_wake_word(unsigned char *to,int size){
    if(size!=(int)sizeof kws_words || wake_mode==WAKE_TEACH || !lab_wake_trained())return 0;
    words_copy(to,&kws_words);
    return 1;
}
// Nothing out of the file reaches the detector unchecked. NaN fails each test.
int lab_wake_word_set(const unsigned char *from,int size){
    static __typeof__(kws_words) w;
    if(size!=(int)sizeof w || wake_mode!=WAKE_OFF)return 0;
    words_copy(&w,from);
    int ok=w.count==KWS_TEMPLATES && w.limit>=KWS_LIMIT_MIN && w.limit<=KWS_LIMIT_MAX && w.spread>=0 && w.spread<=KWS_CONSISTENT;
    for(int i=0;i<KWS_TEMPLATES;i++){
        ok=ok && w.len[i]>=KWS_MIN_T && w.len[i]<=KWS_MAX_T;
        for(int t=0;t<KWS_MAX_T;t++)for(int c=0;c<KWS_CEPS;c++)ok=ok && w.f[i][t][c]>=-1000 && w.f[i][t][c]<=1000;
    }
    if(ok)words_copy(&kws_words,&w);
    return ok;
}
int lab_wake_replies(void){return wake_replies;}
void lab_wake_set_replies(int spoken){wake_replies=!!spoken;lab_render();}
void lab_wake_stop(void){
    if(wake_mode==WAKE_LISTEN || wake_mode==WAKE_TEACH)wake_close();
    if(clip_bytes && cloud_capture==2 && wake_mode==WAKE_HOLD)lab_take_clip(0,0);
    if(wake_mode==WAKE_TEACH)teach_end(0);
    wake_mode=WAKE_OFF;wake_note=NOTE_NONE;wake_resume_at=0;
    lab_render();
}
static void wake_fail(const char *why){
    if(wake_mode==WAKE_TEACH)teach_end(0);
    int restored=wake_close();
    wake_mode=WAKE_OFF;wake_note=NOTE_NONE;wake_resume_at=0;
    if(!restored)why="MIC RESET FAILED / LISTENING OFF";
    if(equal(why,"MIC ERROR / LISTENING OFF")){
        // ALSA diagnostics contain only fixed labels and numeric codes.
        static char message[151]="MIC ERROR / LISTENING OFF / ";
        int n=sizeof("MIC ERROR / LISTENING OFF / ")-1;
        for(int i=0;i<used && n<150;i++){
            char c=output[i];
            message[n++]=c>='a' && c<='z'?c-32:c=='='?' ':c=='_'?' ':c;
        }
        message[n]=0;
        lab_answer(message);
    }else lab_answer(why);
}
static void wake_begin(int mode){
    if(voice_phase==VOICE_LISTENING || wake_mode!=WAKE_OFF)return;
    if(mode==WAKE_TEACH){teach_keep();teach_learned=0;wake_score=-1;}
    capture_local=speech_local;
    answer_text[0]=0;answer_follow=0;
    wake_mode=mode;wake_note=NOTE_NONE;
    wake_display();
    if(!wake_open()){wake_fail("MIC ERROR / LISTENING OFF");return;}
    lab_render();
}
// Needs a taught word. The service checks Wi-Fi, key and lock first.
void lab_wake_start(void){if(lab_wake_trained())wake_begin(WAKE_LISTEN);}
void lab_wake_teach(void){
    if(wake_mode==WAKE_LISTEN || wake_mode==WAKE_HOLD)lab_wake_stop();
    teach_only=0;
    wake_begin(WAKE_TEACH);
}
// Teach again without listening afterwards.
void lab_wake_retrain(void){
    if(wake_mode!=WAKE_OFF)lab_wake_stop();
    teach_only=1;
    wake_begin(WAKE_TEACH);
}
// Close the microphone for a request or a spoken reply. The mode stays on.
void lab_wake_hold(void){
    if(wake_mode!=WAKE_LISTEN)return;
    wake_close();
    wake_mode=WAKE_HOLD;wake_resume_at=0;
}
// After a turn: listen again shortly, only if the mode is still on.
void lab_wake_resume(void){
    if(wake_mode==WAKE_HOLD && !wake_resume_at)wake_resume_at=PCM_CLOCK+WAKE_GUARD;
}
// Stream frames of the last cut, kept for the test and diagnostics only.
static long wake_cut_start,wake_cut_end,wake_cut_word;
// Cut the instruction after the word into the upload clip. Nothing before it.
static int wake_command(int cut){
    handoff.ended=PCM_CLOCK;handoff.pause=(int)(listener.quiet*10);handoff.trimmed=0;handoff.cut=cut;
    voice_lead_reset();
    wake_cut_word=wake_origin+listener.wake_end*KWS_HOP;
    wake_cut_start=wake_origin+listener.cmd_start*KWS_HOP;
    wake_cut_end=wake_origin+listener.cmd_end*KWS_HOP;
    long start=wake_cut_start-wake_base,end=wake_cut_end-wake_base;
    long have=cap.pos/4;
    if(start<0)start=0;
    if(end>have)end=have;
    clip_bytes=end>start?wav16(clip,sizeof clip,samples+2*start,(int)(end-start)):0;
    if(clip_bytes>0)wav16_normalize(clip,clip_bytes);
    int restored=wake_close();
    wake_mode=WAKE_HOLD;wake_resume_at=0;wake_note=NOTE_NONE;
    if(!restored || clip_bytes<=0){
        if(clip_bytes>0)lab_take_clip(0,0);
        if(restored)error("WAV frames",end-start);
        wake_fail(restored?"MIC ERROR / LISTENING OFF":"MIC RESET FAILED / LISTENING OFF");
        return 0;
    }
    cloud_capture=2;
    // The question screen replaces any earlier answer.
    answer_text[0]=0;answer_follow=0;
    for(usize i=0;i<sizeof asked_text;i++)((volatile char*)asked_text)[i]=0;
    // The footer confirms the end of speech before the transcriber starts.
    wake_display();lab_render();
    return 1;
}
// Feed every new frame to the detector. 1: a command clip is ready.
static int wake_consume(void){
    long have=wake_base+cap.pos/4;
    while(wake_fed<have && wake_mode!=WAKE_OFF){
        int used=0;
        int event=kws_feed(&listener,samples+2*(wake_fed-wake_base),(int)(have-wake_fed),&used);
        wake_fed+=used;
        if(event==KWS_HEARD || event==KWS_REJECTED)wake_score=listener.score;
        if(event==KWS_HEARD){wake_note=NOTE_HEARD;wake_display();lab_render();}
        else if(event==KWS_REJECTED && wake_note==NOTE_HEARD)wake_note=NOTE_NONE;
        // Without the closing pause the time limit ended a running sentence.
        else if(event==KWS_COMMAND)return wake_command(listener.quiet<KWS_CMD_QUIET);
        else if(event==KWS_NO_COMMAND){wake_note=NOTE_NO_COMMAND;wake_detector();lab_render();}
        else if(event==KWS_BAD_SAMPLE){wake_note=NOTE_BAD_SAMPLE;lab_render();}
        else if(event==KWS_SAMPLE){
            wake_note=NOTE_NONE;
            if(kws_words.count==KWS_TEMPLATES){
                if(!kws_learn()){wake_fail("WORD NOT LEARNED / SAMPLES DIFFER");return 0;}
                teach_end(1);
                if(teach_only){
                    wake_mode=WAKE_LISTEN;      // the new word stays even if closing fails
                    if(!wake_close()){wake_fail("MIC RESET FAILED / LISTENING OFF");return 0;}
                    wake_mode=WAKE_OFF;lab_render();
                    return 0;
                }
                // Keep the microphone open and go straight to listening.
                wake_mode=WAKE_LISTEN;wake_note=NOTE_LEARNED;
                wake_detector();
            }
            lab_render();
        }
    }
    return 0;
}
// Drop audio the detector no longer needs once the buffer is half full.
static void wake_compact(void){
    long have=cap.pos/4;
    if(have<FRAMES/2)return;
    long keep=wake_origin+kws_keep(&listener)-wake_base;
    if(keep>wake_fed-wake_base)keep=wake_fed-wake_base;
    if(keep<=0)return;
    for(long i=0;i<2*(have-keep);i++)samples[i]=samples[i+2*keep];
    for(long i=2*(have-keep);i<2*have;i++)((volatile short*)samples)[i]=0;
    cap.pos-=keep*4;
    wake_base+=keep;
}
static void draw_wake_meter(int shift){
    struct endpoint e={.wait_seconds=wake_mode==WAKE_LISTEN && wake_note!=NOTE_HEARD,
        .frames=(int)(wake_fed>RATE*99?RATE*99:wake_fed),.peak=(int)(listener.level*8),
        .speaking=listener.state!=KWS_WAIT && listener.state!=KWS_REJECT};
    draw_mic_meter(MIC_Y,&e,wake_levels,shift);
}
// Bounded work per call. Returns 1 when a command clip is ready.
int lab_wake_step(void){
    long now=PCM_CLOCK;
    if(wake_mode==WAKE_HOLD){
        if(!screen_off && wake_resume_at && now>=wake_resume_at){
            wake_resume_at=0;wake_mode=WAKE_LISTEN;wake_note=NOTE_NONE;
            if(!wake_open())wake_fail("MIC ERROR / LISTENING OFF");
            lab_render();
        }
        return 0;
    }
    if(wake_mode!=WAKE_LISTEN && wake_mode!=WAKE_TEACH)return 0;
    if(wake_mode==WAKE_TEACH && now-wake_since>TEACH_LIMIT){wake_fail("NO WORD HEARD / TRY AGAIN");return 0;}
    int status=CAP_MORE;
    for(int i=0;i<VOICE_READS && status==CAP_MORE;i++){
        status=capture_pump();
        if(status==CAP_FAIL)break;
        if(status==CAP_GAP){
            // Never splice interrupted speech into a template or an upload.
            voice_wipe();
            cap.pos=wake_base=wake_fed=0;
            wake_detector();
            int refresh=wake_note==NOTE_HEARD;
            wake_note=NOTE_NONE;
            wake_redraw=0;
            if(refresh)lab_render();
            return 0;
        }
        if(wake_consume())return 1;
        if(wake_mode==WAKE_OFF)return 0;
        wake_compact();
        // Still full: the instruction reached the buffer, end it here.
        if(cap.pos>=(long)sizeof(samples) && listener.state==KWS_AFTER){
            listener.cmd_start=listener.wake_end;
            if(listener.cmd_first-KWS_TAIL>listener.cmd_start)listener.cmd_start=listener.cmd_first-KWS_TAIL;
            listener.cmd_end=listener.frame;
            return wake_command(1);
        }
        if(cap.pos>=(long)sizeof(samples)){error("buffer full",cap.pos);status=CAP_FAIL;}
    }
    if(status==CAP_FAIL){wake_fail("MIC ERROR / LISTENING OFF");return 0;}
    if(now<wake_redraw || voice_phase!=VOICE_IDLE || (!shell_enabled && (view_on || answer_text[0])) || pad_count>=0)return 0;
    wake_redraw=now+VOICE_FRAME_MS;
    if(shell_enabled){shell_footer(1);pan_rows(2176,2560);}
    else{draw_wake_meter(1);pan();}
    return 0;
}
static void draw_wake(void){
    u32 red=pixel(0xff4242);
    if(wake_mode==WAKE_TEACH){
        text(120,600,8,accent,"TEACH THE WORD");
        text(120,700,7,mid,"STAYS ON THIS DEVICE / NOTHING SENT");
        text(120,920,10,ink,"SAY: COMPUTER");
        int end=text(120,1100,10,ink,"SAMPLE ");
        end=num(end,1100,10,ink,kws_words.count+1);
        text(end,1100,10,ink," OF 3");
        text(120,1260,7,mid,wake_note==NOTE_BAD_SAMPLE?"TOO SHORT OR TOO LONG / AGAIN":"PAUSE AFTER EACH ONE");
        draw_wake_meter(0);
        band(BUTTON_Y,dim,ink,"CANCEL",0);
        return;
    }
    text(120,600,8,red,wake_mode==WAKE_HOLD?"LISTENING PAUSED":"LISTENING FOR COMPUTER");
    text(120,700,7,mid,"ONLY WHAT FOLLOWS COMPUTER");
    text(120,780,7,mid,capture_local?"IS TRANSCRIBED HERE / LOCAL":"GOES TO OPENAI / PAID");
    const char *status=wake_note==NOTE_HEARD?"COMPUTER HEARD / GO ON":wake_note==NOTE_NO_COMMAND?
        "NO COMMAND / NOTHING SENT":wake_note==NOTE_LEARNED?"WORD LEARNED / SAY IT NOW":"SAY: COMPUTER, ...";
    text(120,880,7,ink,status);
    if(kws_words.limit>0){
        // Local diagnostics only: the last match and the taught limit.
        int end=text(120,960,6,mid,"LAST MATCH ");
        end=num(end,960,6,mid,wake_score<0?-1:(int)(wake_score*100));
        end=text(end,960,6,mid," / LIMIT ");
        num(end,960,6,mid,(int)(kws_words.limit*100));
    }
    if(capture_local)band(ASK_Y,dim,mid,"REPLIES: TEXT / LOCAL",0);
    else band(ASK_Y,ink,black,wake_replies?"REPLIES: SPOKEN":"REPLIES: TEXT",1);
    band(TRANSCRIBE_Y,dim,ink,"TEACH WORD AGAIN",0);
    if(wake_mode==WAKE_LISTEN)draw_wake_meter(0);
    else band(MIC_Y,dim,mid,"MIC CLOSED",0);
    band(BUTTON_Y,dim,ink,"STOP LISTENING",0);
}
static void draw_wake_chip(void){
    if(wake_mode==WAKE_OFF)return;
    int open=wake_mode!=WAKE_HOLD;
    rect(120,120,560,120,open?pixel(0xff4242):dim);
    text(150,144,8,open?black:ink,open?"MIC ON":"MIC PAUSED");
}
