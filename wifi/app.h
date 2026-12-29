// M19-A, only with GALAXY_APP: one request for a small Lua program. Part of the
// client in api.h, over the same verified TLS connection and with the same model.
//
// stdin:  <key> LF <wish> LF [<current program>]        end of file
// stdout: APP1 <input tokens|-1> <output tokens|-1> <kind> <bytes> LF <bytes>
//   P  a complete, checked answer: the Lua source, 1 to 65536 bytes
//   N  the model says it is not possible: its sentence in the letters of the display
//   E  no program, the exit code says why, only the tokens are known
// app_mode 2 is the way "make" of M20: the same with make_instructions added.
// Nothing is written before the whole answer has arrived and passed every check.
// Exactly one POST. No repair, no second attempt, no redirect.
#include "app_prompt.h"
enum { APP_WISH_MAX=400, APP_SOURCE_MAX=65536, APP_TOKENS_MAX=12000 };
// Exit codes of this mode, next to those of http_result().
enum { APP_INCOMPLETE=27, APP_REFUSED=28, APP_LONG=29 };
static struct { json_object *found;const char *text;size_t size;int possible,why;long in,out; } app_reply;

static json_object *app_request_body(const char *wish,const char *program){
    static const char *const names[]={"possible","title","say","program"};
    size_t room=strlen(wish)+strlen(program)+40;
    char *input=malloc(room);
    json_object *body=json_object_new_object(),*reasoning=json_object_new_object(),*text=json_object_new_object(),
        *format=json_object_new_object(),*schema=json_object_new_object(),*props=json_object_new_object(),*required=json_object_new_array();
    if(!input || !body || !reasoning || !text || !format || !schema || !props || !required)exit(26);
    // Only the wish, and for a change the program it is about.
    snprintf(input,room,program[0]?"Wish: %s\n\nCurrent program:\n%s":"Wish: %s",wish,program);
    for(int i=0;i<4;i++){
        json_object *prop=json_object_new_object();
        json_object_object_add(prop,"type",json_object_new_string(i?"string":"boolean"));
        json_object_object_add(props,names[i],prop);
        json_object_array_add(required,json_object_new_string(names[i]));
    }
    json_object_object_add(schema,"type",json_object_new_string("object"));
    json_object_object_add(schema,"additionalProperties",json_object_new_boolean(0));
    json_object_object_add(schema,"required",required);
    json_object_object_add(schema,"properties",props);
    json_object_object_add(format,"type",json_object_new_string("json_schema"));
    json_object_object_add(format,"name",json_object_new_string("majel_program"));
    json_object_object_add(format,"strict",json_object_new_boolean(1));
    json_object_object_add(format,"schema",schema);
    json_object_object_add(text,"format",format);
    json_object_object_add(reasoning,"effort",json_object_new_string("medium"));
    json_object_object_add(body,"model",json_object_new_string("gpt-6-luna"));
    json_object_object_add(body,"store",json_object_new_boolean(0));
    json_object_object_add(body,"reasoning",reasoning);
    json_object_object_add(body,"max_output_tokens",json_object_new_int(APP_TOKENS_MAX));
    char rules[sizeof app_instructions+sizeof make_instructions];
    snprintf(rules,sizeof rules,"%s%s",app_instructions,app_mode==2?make_instructions:"");
    json_object_object_add(body,"instructions",json_object_new_string(rules));
    json_object_object_add(body,"input",json_object_new_string(input));
    json_object_object_add(body,"text",text);
    OPENSSL_cleanse(input,room);free(input);
    return body;
}
static int app_send_request(SSL *s,char *data){
    char *wish=strchr(data,'\n'),*program=wish?strchr(wish+1,'\n'):NULL;
    if(!program)return 26;
    *wish++=0;*program++=0;
    size_t key=strlen(data),n=strlen(wish);
    if(strncmp(data,"sk-",3) || key<12 || key>512 ||
       strspn(data,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=key ||
       !n || n>APP_WISH_MAX || strlen(program)>APP_SOURCE_MAX)return 26;
    for(const unsigned char *p=(void*)wish;*p;p++)if(*p<32 || *p==127)return 26;
    json_object *body=app_request_body(wish,program);
    const char *encoded=json_object_to_json_string_ext(body,JSON_C_TO_STRING_PLAIN);
    char head[1024];
    int size=encoded?(int)strlen(encoded):0;
    int len=size?snprintf(head,sizeof head,"POST /v1/responses HTTP/1.1\r\nHost: api.openai.com\r\n"
        "Authorization: Bearer %s\r\nContent-Type: application/json\r\n"
        "Content-Length: %d\r\nConnection: close\r\n\r\n",data,size):0;
    int ok=len>0 && len<(int)sizeof head && stt_send(s,(unsigned char*)head,len) && stt_send(s,(const unsigned char*)encoded,size);
    OPENSSL_cleanse(head,sizeof head);
    json_object_put(body);
    return ok?0:18;
}
static long app_count(json_object *usage,const char *name){
    json_object *v=field(usage,name);
    long n=json_object_is_type(v,json_type_int)?(long)json_object_get_int64(v):-1;
    return n>=0 && n<=100000000?n:-1;
}
// The four fields of the schema and nothing else, each of its type.
static int app_fields(json_object *v){
    const char *text;
    return json_object_is_type(v,json_type_object) && json_object_object_length(v)==4 &&
        json_object_is_type(field(v,"possible"),json_type_boolean) &&
        exact_string(field(v,"title"),&text) && exact_string(field(v,"say"),&text) && exact_string(field(v,"program"),&text);
}
static int app_answer(const char *body,char out[OUT_MAX]){
    json_object *root=response_object(body);
    json_object *usage=field(root,"usage"),*items=field(root,"output");
    app_reply.in=app_count(usage,"input_tokens");app_reply.out=app_count(usage,"output_tokens");
    app_reply.why=25;
    if(app_reply.in<0 || app_reply.out<0)app_reply.in=app_reply.out=-1;
    if(!matches(root,"status","completed")){
        if(matches(root,"status","incomplete"))app_reply.why=APP_INCOMPLETE;
        goto done;
    }
    if(!json_object_is_type(items,json_type_array))goto done;
    for(size_t i=0;i<json_object_array_length(items);i++){
        json_object *item=json_object_array_get_idx(items,i),*parts=field(item,"content");
        if(matches(item,"type","reasoning"))continue;
        if(!matches(item,"type","message") || !json_object_is_type(parts,json_type_array))goto done;
        for(size_t j=0;j<json_object_array_length(parts);j++){
            json_object *part=json_object_array_get_idx(parts,j);
            const char *text;
            if(matches(part,"type","refusal")){app_reply.why=APP_REFUSED;goto done;}
            if(!matches(part,"type","output_text") || !exact_string(field(part,"text"),&text))goto done;
            // As in M17: sometimes more than one message comes, the last valid one counts.
            json_object *v=strict_object(text,strlen(text));
            if(app_fields(v)){json_object_put(app_reply.found);app_reply.found=v;}
            else json_object_put(v);
        }
    }
    if(!app_reply.found)goto done;
    app_reply.possible=json_object_get_boolean(field(app_reply.found,"possible"));
    if(!app_reply.possible){
        voice_request=1;                    // up to 400 cells
        int n=render((const unsigned char*)json_object_get_string(field(app_reply.found,"say")),out);
        out[n]=0;
        app_reply.text=out;app_reply.size=n;app_reply.why=0;
        goto done;
    }
    app_reply.text=json_object_get_string(field(app_reply.found,"program"));
    app_reply.size=strlen(app_reply.text);
    app_reply.why=app_reply.size>APP_SOURCE_MAX?APP_LONG:strspn(app_reply.text," \t\r\n")==app_reply.size?25:0;
done:
    json_object_put(root);
    return !app_reply.why;
}
static int app_exchange(SSL *s){
    static char secret[513+APP_WISH_MAX+2+APP_SOURCE_MAX+1];
    char out[OUT_MAX]={0};
    size_t used=0;
    int rc=26;
    while(used<sizeof secret-1){
        ssize_t n=read(0,secret+used,sizeof secret-1-used);
        if(n<0 && errno==EINTR)continue;
        if(n<0)goto done;
        if(!n)break;
        used+=n;
    }
    if(used==sizeof secret-1 || used!=strlen(secret))goto done;
    rc=app_send_request(s,secret);
    OPENSSL_cleanse(secret,sizeof secret);
    if(rc)goto done;
    rc=18;
    http_parser parser;
    http_parser_init(&parser,HTTP_RESPONSE);
    while(!response.complete){
        char chunk[4096];
        int n=SSL_read(s,chunk,sizeof chunk);
        if(n<=0 || http_parser_execute(&parser,&callbacks,chunk,n)!=(size_t)n)goto done;
    }
    app_reply.in=app_reply.out=-1;
    rc=http_result(&parser,out,app_answer);
    if(rc==25 && app_reply.why)rc=app_reply.why;
    char head[80];
    size_t size=rc?0:app_reply.size;
    int n=snprintf(head,sizeof head,"APP1 %ld %ld %c %zu\n",app_reply.in,app_reply.out,rc?'E':app_reply.possible?'P':'N',size);
    const char *part[]={head,app_reply.text};
    size_t left[]={n,size};
    for(int i=0;i<2;i++)while(left[i]){
        ssize_t wrote=write(1,part[i],left[i]);
        if(wrote<0 && errno==EINTR)continue;
        if(wrote<=0){rc=18;goto done;}
        part[i]+=wrote;left[i]-=wrote;
    }
done:
    json_object_put(app_reply.found);
    memset(&app_reply,0,sizeof app_reply);
    OPENSSL_cleanse(&response,sizeof response);
    OPENSSL_cleanse(secret,sizeof secret);
    OPENSSL_cleanse(out,sizeof out);
    return rc;
}
