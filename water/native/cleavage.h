/* Refined facets are candidate crack paths, not compulsory cuts.
 * Compare the opening traction across each shared edge with local
 * toughness. A long edge can arrest a crack; a short, highly loaded
 * ligament and a pre-existing material flaw both favour separation. */
static void arrest(int n,V3 load,float radius,float critical){
    float area_sum[SHARDS];
    for(int i=0;i<n;i++){parent_patch[i]=i;body.join[i]=0;
        CrackFace f=face[i];
        area_sum[i]=face_area2(point[f.a].p,point[f.b].p,point[f.c].p);
    }
    float onset=body.impact/ss_fmax(.001f,critical);
    for(int pass=0;pass<2;pass++)for(int i=0;i<n;i++){
        CrackFace f=face[i];
        int corner[3]={f.a,f.b,f.c};
        for(int k=0;k<3;k++){
            int a=corner[k],b=corner[(k+1)%3],c=corner[(k+2)%3];
            int j=i+1,d=-1;
            for(;j<n;j++)if(face[j].base==f.base&&(d=other_corner(face[j],a,b))>=0)break;
            if(j>=n)continue;
            int x=parent_patch[i],y=parent_patch[j];
            if(!pass){
                if(x==y)continue;
                V3 A=point[a].p,B=point[b].p,C=point[c].p,D=point[d].p;
                V3 tangent=v3_norm(v3_sub(B,A));
                V3 n1=v3_norm(v3_cross(tangent,v3_sub(C,A)));
                V3 n2=v3_norm(v3_cross(v3_sub(D,A),tangent));
                if(v3_dot(n1,n2)<.86f)continue;
                V3 midpoint=v3_mix(A,B,.5f),lever=v3_sub(midpoint,load);
                float rr=radius*radius,r2=v3_dot(lever,lever);
                float shear=ss_abs(v3_dot(tangent,lever))/ss_sqrt(.001f*rr+r2);
                float opening=(.42f+.84f*shear)*(.51f+.86f/(.47f+r2/rr));
                float stress=opening*ss_sqrt(onset);
                float resistance=resistance_at(midpoint,radius);
                float area=face_area2(A,B,C)+face_area2(A,B,D);
                float span=separation2(A,B);
                // Limited correlation length of a bent wall. The base
                // has a larger process zone because it is thicker.
                float zone=rr*(f.base?1.5f:2.4f)/ss_fmax(1.f,onset);
                if(area_sum[x]+area_sum[y]>ss_fmax(zone,area)||area>span*3.2f||
                   stress>(f.base?1.65f:1.35f)*resistance)continue;
                int r=x<y?x:y,other=x<y?y:x;
                for(int z=0;z<n;z++)if(parent_patch[z]==other)parent_patch[z]=r;
                area_sum[r]+=area_sum[other];
            }else if(x==y){
                CrackFace g=face[j];
                int opposite[3]={g.a,g.b,g.c};
                for(int m=0;m<3;m++){
                    int u=opposite[m],v=opposite[(m+1)%3];
                    if((a==u&&b==v)||(a==v&&b==u)){
                        body.join[i]|=(uint32_t)(j+1)<<(9*k);
                        body.join[j]|=(uint32_t)(i+1)<<(9*m);
                    }
                }
            }
        }
    }
    body.groups=0;
    for(int i=0;i<n;i++)if(parent_patch[i]==i)body.groups++;
}
