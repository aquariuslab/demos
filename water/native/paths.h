/* One tree of interventions for the vessel. A coordinate is (arrival,
 * last intervention, elapsed ticks). Never allocate an edge for free
 * motion. A node's identity includes every decision which preceded it. */
typedef struct {
    double rb,rr,height,base,wall,form,index,kind,visible;
} VesselShape;
typedef struct {
    double x,y,steps;
    uint32_t lo,mid,hi;
    int32_t shift;
    uint32_t folds;
} Finger;
typedef struct Path Path;
struct Path {
    void *delta,*recipe,*marks;
    int32_t tier;
    VesselShape *shape;
    Finger *touch;
    double at;
    Path *older,*jump,*marked,*touched;
    VesselShape *geometry;
    uint32_t depth;
};
_Static_assert(__builtin_offsetof(Path,at)==24,"path wire prefix");
typedef struct Future Future;
struct Future {
    double first,count;
    Path *tail;
    Future *older,*jump,*same_bucket;
    uint32_t id;
    Future *left,*right;
    uint32_t ordinal;
};
static Path *tip;
static Future *original,*revision,*latest,*by_coordinate[256];
static uint32_t last_future_id;

/* Binary ancestor links with one skip per node. Two adjacent equal
 * intervals coalesce into a single interval of length 2k+1. */
static uint32_t depth(Path *p){return p?p->depth:0;}
static Path *prefix(Path *p,double end){
    while(p && p->at>=end)p=p->jump && p->jump->at>=end ? p->jump:p->older;
    return p;
}
SS_EXPORT uint32_t ss_path_count(void){return depth(tip);}
SS_EXPORT Path *ss_path_at(double slot){
    Path *p=prefix(tip,slot+1);
    return p && p->at==slot?p:0;
}
SS_EXPORT VesselShape *ss_path_shape(double end){
    Path *p=prefix(tip,end);
    return p?p->geometry:0;
}
SS_EXPORT void ss_path_push(double at,void *delta,void *recipe,void *marks,int tier,
                           int form,int index,int kind,int visible,double rb,double rr,
                           double height,double base,double wall){
    if(ss_in_child || (tip && at<=tip->at))__builtin_trap();
    Path *p=retain(0,sizeof(Path)),*a=tip,*j=a?a->jump:0;
    VesselShape shape={rb,rr,height,base,wall,form,index,kind,visible};
    VesselShape *s=form<0?0:retain(&shape,sizeof shape);
    *p=(Path){.at=at,.older=a,.jump=j && depth(a)-depth(j)==depth(j)-depth(j->jump)?j->jump:a,
              .depth=depth(a)+1,.delta=delta,.recipe=recipe,.marks=marks,.tier=tier,
              .shape=s,.geometry=s?s:a?a->geometry:0,.marked=marks?p:a?a->marked:0,
              .touched=a?a->touched:0};
    tip=p;
}
SS_EXPORT Finger *ss_path_touch(double at,double x,double y,double steps,uint32_t lo,
                                uint32_t mid,uint32_t hi,int shift,uint32_t folds){
    if(!tip || tip->at!=at || tip->touch || ss_in_child)return 0;
    Finger f={x,y,steps,lo,mid,hi,shift,folds};
    tip->touched=tip;
    return tip->touch=retain(&f,sizeof f);
}
SS_EXPORT Path *ss_path_finger(double end){
    Path *p=prefix(tip,end);
    return p?p->touched:0;
}
extern int ss_mark_flip(uint32_t,uint32_t,uint64_t,uint32_t);
typedef struct { uint64_t word; uint32_t sheet,lane; } MarkChange;
static void apply_marks(Path *p,int forward){
    MarkChange *start=p->marks;
    unsigned n=length_of(start)/sizeof(MarkChange);
    for(unsigned i=0;i<n;i++){
        MarkChange a=start[forward?i:n-1-i];
        if(!ss_mark_flip(a.lane,a.sheet,a.word>>8,a.word&255))__builtin_trap();
    }
}
/* Forward order matters when a strip is removed and a second strip
 * takes its place. Visit only marked nodes, with bounded stack depth. */
static void cross_path(Path *p,double lo,int forward){
    Path *block[32];
    unsigned n=0;
    while(p && p->at>=lo){
        if(!forward)apply_marks(p,0);
        else block[n++]=p;
        p=p->older?p->older->marked:0;
        if(n==32 && p && p->at>=lo){
            double split=lo+(p->at-lo)*.5;
            Path *a=prefix(p,split);
            cross_path(a?a->marked:0,lo,1);
            cross_path(p,split,1);
            break;
        }
    }
    while(n)apply_marks(block[--n],1);
}
static void changes(Path *tail,double from,double to){
    if(from==to)return;
    Path *p=prefix(tail,from<to?to:from);
    if(p)cross_path(p->marked,from<to?from:to,from<to);
}
SS_EXPORT void ss_path_cross(double from,double to){changes(tip,from,to);}
// Each material interval has a single physical basis. Its packet
// changes have a directed order (ss_path_cross); any changes to the
// actual slab are XOR operands and commute. A marks-only node has no
// slab payload. A recipe or a gap separates two physical intervals.
static Path *material_prefix(Path *p,double *date,double limit){
    while(*date>limit && p && p->at==*date-1 && !p->recipe){
        *date=p->at;
        p=p->older;
    }
    return p;
}
static void cross_material(Path *p,Path *stop){
    for(;p!=stop;p=p->older){
        if(p->delta && !apply_live(p->delta,length_of(p->delta)/4,ss_current))__builtin_trap();
    }
}
SS_EXPORT int ss_path_invert(double from,double to){
    if(ss_in_child || from==to || from<0 || to<0)return 0;
    double lo=from<to?from:to,hi=from<to?to:from;
    Path *upper=prefix(tip,hi);
    Path *end=material_prefix(upper,&hi,lo);
    if(hi==lo){
        cross_material(upper,end);
        return 1;
    }
    // A mixed span can use two already resident physical operands.
    // Validate both before touching either live bank. This is an
    // endpoint-assisted translation, not an inverse of the free solver.
    Path *lower=prefix(end,lo);
    Path *start=material_prefix(lower,&lo,0);
    Sample *a=locate(lo),*b=locate(hi);
    if(!a || !b)return 0;
    uint32_t *live=ss_current,*previous=ss_previous;
    for(unsigned i=0;i<SS_WORDS;i++){
        uint32_t d=a->slab[i]^b->slab[i];
        live[i]^=d;
        previous[i]^=d;
    }
    cross_material(lower,start);
    cross_material(upper,end);
    return 2;
}
static Future *ticket(uint32_t id){
    Future *p=latest;
    while(p && p->id>id)p=p->jump && p->jump->id>=id?p->jump:p->older;
    return p && p->id==id?p:0;
}
SS_EXPORT uint32_t ss_future_recent(uint32_t offset){
    Future *p=latest && latest->id>offset?ticket(latest->id-offset):0;
    return p?p->id:0;
}
SS_EXPORT const Future *ss_future_read(uint32_t id){return ticket(id);}

/* Up to four of the existing coarse samples become alternate endpoint hints
 * only when time first branches. Invalidation loses no path, mark or
 * geometry. A hint can never be used as another path's basis. */
static unsigned next_hint;
static Sample *find_hint(uint32_t id){
    for(unsigned i=coarse_limit;i<COARSE;i++)if(far_axis[i].at==-1.-id)return far_axis+i;
    return 0;
}
SS_EXPORT uint32_t ss_future_save(double first_at,double count){
    if(ss_in_child || count<0)return 0;
    Path *tail=prefix(tip,count);
    unsigned k=(((uintptr_t)tail>>4)^((uint64_t)count*37u)^(uint64_t)(int64_t)first_at)&255;
    Future *f=by_coordinate[k];
    while(f && !(f->tail==tail && f->first==first_at && f->count==count))f=f->same_bucket;
    if(!f){
        if(last_future_id==UINT32_MAX)__builtin_trap();
        Future *a=latest,*j=a?a->jump:0;
        f=retain(0,sizeof *f);
        *f=(Future){.tail=tail,.first=first_at,.count=count,.id=++last_future_id,.older=a,
          .jump=j && j->jump && a->id-j->id==j->id-j->jump->id?j->jump:a,
          .same_bucket=by_coordinate[k]};
        latest=by_coordinate[k]=f;
    }
    if(count>0 && !find_hint(f->id)){
        Sample *p=locate(count);
        if(p){
            // Four separate branches can be at the same instant. Borrow
            // slots on demand. The first 12 coarse cells remain available.
            unsigned i=coarse_limit>COARSE-4 ? --coarse_limit : COARSE-1-(next_hint++%4);

            if(p!=far_axis+i)store_sample(far_axis+i,-1.-f->id,p->slab);
            else p->at=-1.-f->id;

        }
    }
    return f->id;
}
SS_EXPORT void ss_path_fork(double at){tip=prefix(tip,at);}

/* Find the first unshared intervention. Comparing slots or observations
 * alone would merge paths which react differently at the next contact. */
SS_EXPORT double ss_future_common(uint32_t id,double first_at,double head){
    Future *f=ticket(id);
    if(!f || f->first!=first_at)return 0;
    double hi=head<f->count?head:f->count;
    Path *a=prefix(tip,hi),*b=prefix(f->tail,hi);
    if(a==b)return hi;
    double lo=0;
    while(hi-lo>1){
        double mid=lo+(double)((uint64_t)(hi-lo)/2);
        if(prefix(a,mid)==prefix(b,mid))lo=mid;
        else hi=mid;
    }
    return lo;
}
SS_EXPORT int ss_future_hot(uint32_t id){return !!find_hint(id);}
SS_EXPORT int ss_future_take(uint32_t id,double from,double common,int hot){
    Future *f=ticket(id);
    Sample *s=hot?find_hint(id):0;
    if(!f || ss_in_child || (hot && !s))return 0;
    changes(tip,from,common);
    tip=f->tail;
    revision=f->left?f:0;
    original=0;
    ss_visit_cut(common);
    if(s){
        changes(tip,common,f->count);
        __builtin_memcpy(ss_previous,s->slab,sizeof s->slab);
        ss_visit_load();
        // A stride ticket shares its near address with the preceding
        // date. Reuse a matching endpoint, or place it on the same
        // axis ordinary motion would have chosen.
        if(!locate(f->count)){
            if((uint64_t)f->count%STRIDE==0)checkpoint(f->count);
            else store_sample(recent(f->count),f->count,s->slab);
        }
    }
    return 1;
}
static void reset_paths(void){
    tip=0;latest=original=revision=0;next_hint=0;coarse_limit=COARSE;
    __builtin_memset(by_coordinate,0,sizeof by_coordinate);
}

/* Same-date groups are linked only by explicit return gestures. A ticket
 * for a different pour at the same date is never admitted by coincidence. */
SS_EXPORT void ss_compare_start(uint32_t id){original=ticket(id);revision=0;}
SS_EXPORT int ss_compare_due(double at){
    return original && !revision && at==original->first+original->count;
}
SS_EXPORT int ss_compare_end(uint32_t id){
    Future *p=ticket(id),*a=original;
    if(!p || !ss_compare_due(p->first+p->count) || p==a || p->left)return 0;
    if(!a->left){a->left=a->right=a;a->ordinal=1;}
    p->left=a;p->right=a->right;
    p->ordinal=a->ordinal+1;
    for(Future *q=p->right;q->ordinal>a->ordinal;q=q->right)q->ordinal++;
    a->right->left=p;a->right=p;
    revision=p;
    return 1;
}
SS_EXPORT uint32_t ss_compare_side(int side,double at){
    Future *p=revision;
    if(!p || at!=p->first+p->count || tip!=p->tail)return 0;
    return side?(side<0?p->left:p->right)->id:p->ordinal;
}
