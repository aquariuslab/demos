/* A face is an integration patch. Only an open cut is an interface.
 * The three nine-bit neighbours live in the visit, not in transient BVH
 * order. A zero neighbour is an exposed edge. Rebuild this small index
 * from the current visit whenever pressure or time changes hands. */
static int parent_patch[SHARDS],next_patch[SHARDS];
static V3 free_centre[SHARDS];

static void bonded_index(void){
    const int n=(int)body.count;
    for(int i=0;i<n;i++){parent_patch[i]=i;next_patch[i]=-1;}
    for(int i=0;i<n;i++){
        uint32_t joints=body.join[i];
        for(;joints;joints>>=9){
            int j=(int)(joints&511)-1;
            if(j<=i||j>=n)continue;
            int a=i,b=j;
            while(parent_patch[a]!=a)a=parent_patch[a];
            while(parent_patch[b]!=b)b=parent_patch[b];
            if(a<b)parent_patch[b]=a;else parent_patch[a]=b;
        }
    }
    for(int i=n-1;i>=0;i--){
        int r=i;while(parent_patch[r]!=r)r=parent_patch[r];
        if(i!=r){parent_patch[i]=r;next_patch[i]=next_patch[r];next_patch[r]=i;}
    }
}
