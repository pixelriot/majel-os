// Linux ALSA control ABI, LP64. Only the fields used for enumeration.
struct control_id {u32 num,iface,device,sub; char name[44]; u32 index;};
struct control_list {u32 offset,space,used,count; struct control_id *ids; char reserved[50];};
struct control_info {
    struct control_id id;
    u32 type,access,count,owner;
    union { long range[3]; struct {u32 items,item;char name[64];} choice; char reserved[128]; } value;
    char reserved[64];
};
struct control_value {
    struct control_id id; u32 indirect;
    union {long integers[128];u32 items[128];} data;
    char reserved[128];
};
_Static_assert(sizeof(struct control_id)==64,"id");
_Static_assert(sizeof(struct control_list)==80,"list");
_Static_assert(sizeof(struct control_info)==272,"info");
_Static_assert(sizeof(struct control_value)==1224,"value");
enum { CTL_LIST=0xc0505510U, CTL_INFO=0xc1105511U, CTL_READ=0xc4c85512U };
static char output[2048];
static int used;

static void put(char c){if(used<2046)output[used++]=c;}
static void string(const char *s){while(*s)put(*s++);}
static void decimal(long n){
    if(n<0)put('-');
    usize v=n<0?0UL-(usize)n:(usize)n;
    char digits[24];int i=0;
    do{digits[i++]='0'+v%10;v/=10;}while(v);
    while(i)put(digits[--i]);
}
