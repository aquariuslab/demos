/* Reorder only the optical walk. The contact solver continues to visit
 * pieces in its original order, independent of the observer. Sweep the
 * surface-area cost of every cut along each axis (PBRT, 4e, section 7.3).
 * The three orderings are sorted once and stably partitioned at a cut. */
typedef struct {float low[3],high[3];} ShardBox;
static ShardBox box[SHARDS];
static int sorted[3][SHARDS],side_of_cut[SHARDS],reorder[SHARDS];
static float prefix[SHARDS];

static ShardBox enclose(ShardBox a,ShardBox b){
    for(int k=0;k<3;k++){
        a.low[k]=ss_fmin(a.low[k],b.low[k]);
        a.high[k]=ss_fmax(a.high[k],b.high[k]);
    }
    return a;
}
static float half_area(ShardBox a){
    float x=a.high[0]-a.low[0],y=a.high[1]-a.low[1],z=a.high[2]-a.low[2];
    return x*y+y*z+x*z;
}
// The last three texels carry the rigid map back to the wall at impact.
// The original glass base and freshly broken edges have no reed pattern.
static void material_map(float *out,int i){
    WallPatch t=body.rest[i];
    if(t.a.y==0)return;
    Piece *f=body.part+i;
    V3 rest[3]={v3_norm(v3_sub(t.b,t.a)),{0},v3(0,0,0)};
    rest[2]=v3_norm(v3_cross(rest[0],v3_sub(t.c,t.a)));
    rest[1]=v3_cross(rest[2],rest[0]);
    V3 x=v3_norm(v3_sub(f->b,f->a)),origin=v3_add(f->p,f->a);
    V3 z=v3_norm(v3_cross(x,v3_sub(f->c,f->a))),y=v3_cross(z,x);
    float c[3][4]={{rest[0].x,rest[1].x,rest[2].x,t.a.x},
                   {rest[0].y,rest[1].y,rest[2].y,t.a.y},
                   {rest[0].z,rest[1].z,rest[2].z,t.a.z}};
    for(int k=0;k<3;k++){
        V3 row=v3_add(v3_mul(x,c[k][0]),v3_add(v3_mul(y,c[k][1]),v3_mul(z,c[k][2])));
        put3(out+4*k,row);
        out[4*k+3]=c[k][3]-v3_dot(row,origin);
    }
}
static void optical_branch(int lo,int hi){
    if(hi-lo==1){
        int i=sorted[0][lo];
        order[lo]=i;
        float *leaf=tree[nodes];
        branch(lo,hi); // identical geometry, thickness and piece identity
        material_map(leaf+20,i);
        for(int j=0;j<3;j++){
            leaf[j]=box[i].low[j];
            leaf[j+4]=box[i].high[j];
        }
        return;
    }
    int cut=(lo+hi)/2,axis=0;
    float cost=1.e30f;
    // Bound the recursion depth even for a spray with isolated outliers.
    int minimum=(hi-lo+7)/8;
    for(int k=0;k<3;k++){
        int *ids=sorted[k];
        ShardBox left=box[ids[lo]],right=box[ids[hi-1]];
        for(int i=lo;i<hi-minimum;i++){
            if(i!=lo)left=enclose(left,box[ids[i]]);
            prefix[i]=half_area(left)*(i+1-lo);
        }
        for(int i=hi-1;i>=lo+minimum;i--){
            if(i!=hi-1)right=enclose(right,box[ids[i]]);
            if(hi-i<minimum)continue;
            float c=prefix[i-1]+half_area(right)*(hi-i);
            if(c<cost){cost=c;cut=i;axis=k;}
        }
    }
    for(int j=lo;j<hi;j++)side_of_cut[sorted[axis][j]]=j>=cut;
    for(int k=0;k<3;k++)if(k!=axis){
        int l=lo,r=cut;
        for(int j=lo;j<hi;j++){
            int id=sorted[k][j];
            reorder[side_of_cut[id]?r++:l++]=id;
        }
        for(int j=lo;j<hi;j++)sorted[k][j]=reorder[j];
    }
    float *node=tree[nodes++];
    float *left=tree[nodes];
    int forward=plate.lens[axis]<axis_value(sorted[axis][cut],axis);
    optical_branch(forward?lo:cut,forward?cut:hi);
    float *right=tree[nodes];
    optical_branch(forward?cut:lo,forward?hi:cut);
    for(int k=0;k<3;k++){
        node[k]=ss_fmin(left[k],right[k]);
        node[k+4]=ss_fmax(left[k+4],right[k+4]);
    }
    node[3]=(float)nodes;node[7]=0;
}
static void index_glass_light(void){
    nodes=0;
    const int n=(int)body.count;
    // Unused leaf fields also cross the CPU/GPU boundary.
    __builtin_memset(tree,0,(n?2*n-1:1)*sizeof *tree);
    if(!n)return;
    for(int i=0;i<n;i++){
        Piece *s=body.part+i;
        V3 a=v3_add(s->p,s->a),b=v3_add(s->p,s->b),c=v3_add(s->p,s->c);
        V3 normal=v3_cross(v3_sub(b,a),v3_sub(c,a));
        float scale=s->half/ss_sqrt(ss_fmax(1.e-30f,v3_dot(normal,normal)));
        float points[3][3]={{a.x,a.y,a.z},{b.x,b.y,b.z},{c.x,c.y,c.z}};
        float pad[3]={ss_abs(normal.x)*scale,ss_abs(normal.y)*scale,ss_abs(normal.z)*scale};
        for(int j=0;j<3;j++){
            float u=points[0][j],v=points[1][j],w=points[2][j];
            // A prism extends along its face normal. Retain roundoff room.
            box[i].low[j]=ss_fmin(u,ss_fmin(v,w))-pad[j]-.00002f;
            box[i].high[j]=ss_fmax(u,ss_fmax(v,w))+pad[j]+.00002f;
            int k=i;
            while(k>0 && axis_value(sorted[j][k-1],j)>axis_value(i,j)){
                sorted[j][k]=sorted[j][k-1];k--;
            }
            sorted[j][k]=i;
        }
    }
    optical_branch(0,n);
    // Two unused components in the existing leaf encode three neighbours.
    // Ten bits per destination suffice for 2*SHARDS-1 nodes and a null.
    for(int k=0;k<nodes;k++)if(tree[k][7]>0)reorder[(int)tree[k][11]]=k+1;
    for(int k=0;k<nodes;k++)if(tree[k][7]>0){
        uint32_t q=body.join[(int)tree[k][11]];
        int a=q&511,b=(q>>9)&511,c=q>>18;
        tree[k][15]=(float)((a?reorder[a-1]:0)+1024*(b?reorder[b-1]:0));
        tree[k][19]=(float)(c?reorder[c-1]:0);
    }
}
