#include "Common.hlsli"

// t0: 当前阶段颜色，t15: 运动向量、上一帧期望深度及当前线性深度。
Texture2D<float4> geometry : register(t15);
Texture2D<float4> ambientLight : register(t16);
Texture2D<float4> sunLight : register(t17);
Texture2D<float4> history : register(t18);
cbuffer Settings : register(b3) {
    float4 settings; // AO mode, radius, contact distance, valid history
    float4 balance;
};
struct Input { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
float3 fetch(float2 uv) { return g_ovTex.SampleLevel(g_samp,uv,0).rgb; }
float depthAt(float2 uv) { return geometry.Load(int3(clamp(int2(uv*g_screen.yx),0,int2(g_screen.yx)-1),0)).w; }
float3 viewPoint(float2 uv, float z) {
    float2 ndc = (uv*2-1) * float2(g_camUp.w,-1) - g_effects.zw * float2(g_camUp.w,1);
    return float3(ndc*g_camRight.w,1) * z;
}
float3 surfaceNormal(float2 uv, float3 p) {
    float2 dx = float2(1/g_screen.y,0), dy = float2(0,1/g_screen.x);
    float3 a = viewPoint(uv+dx,depthAt(uv+dx))-p, b = p-viewPoint(uv-dx,depthAt(uv-dx));
    float3 c = viewPoint(uv+dy,depthAt(uv+dy))-p, d = p-viewPoint(uv-dy,depthAt(uv-dy));
    float3 n = cross(abs(a.z)<abs(b.z)?a:b,abs(c.z)<abs(d.z)?c:d);
    return dot(n,n)>1e-14 ? normalize(n) : float3(0,0,-1);
}
float4 Ambient(Input i) : SV_Target {
    float2 uv=i.uv;
    float z = depthAt(uv);
    float3 color = fetch(uv);
    if (z <= 0) return float4(color,1);
    float3 p=viewPoint(uv,z), n=surfaceNormal(uv,p);
    float radius = settings.y;
    float scale = clamp(radius*g_screen.x/(2*z*g_camRight.w),2,80);
    float sum=0;
    [unroll] for (int k=0;k<8;k++) {
        float angle = (k+0.125)*0.78539816;
        float2 delta = float2(cos(angle),sin(angle))*scale/g_screen.yx;
        float horizon=0;
        [unroll] for (int j=1;j<=4;j++) {
            float2 q = uv+delta*(j*j/16.0);
            float h = depthAt(q);
            float3 offset = viewPoint(q,h)-p;
            float len = max(0.00001,length(offset));
            float weight = saturate(1-len/radius)*saturate(1-abs(h-z)/radius);
            float occ = saturate(dot(n,offset)/len-0.06)*weight;
            if (h <= 0 || any(q<0) || any(q>1)) occ = 0;
            horizon = settings.x > 1.5 ? max(horizon,occ) : horizon+0.25*occ;
        }
        sum+=horizon;
    }
    float4 ambient = ambientLight.Load(int3(i.pos.xy,0));
    float ao = saturate(1-sum*0.22);
    if (balance.w == 1) return float4(ao.xxx,1);
    return float4(max(0,color-ambient.rgb*saturate(1-ao)),1);
}
float4 Contact(Input i) : SV_Target {
    float3 color = fetch(i.uv);
    float z = depthAt(i.uv);
    if (z <= 0) return float4(color,1);
    float3 p=viewPoint(i.uv,z), n=surfaceNormal(i.uv,p);
    float3 L=-float3(dot(g_sunDir.xyz,g_camRight.xyz),dot(g_sunDir.xyz,g_camUp.xyz),dot(g_sunDir.xyz,g_camFwd.xyz));
    float visibility=1;
    if (dot(n,L)>0.03 && g_sunDir.w>0) {
        [loop] for (int k=1;k<=12;k++) {
            float3 q=p+n*max(0.005,z*0.0003)+L*(settings.z*k/12);
            if(q.z<=0) break;
            float2 uv = (q.xy/(q.z*g_camRight.w)+g_effects.zw)*float2(0.5/g_camUp.w,-0.5)+0.5;
            if(any(uv<0)||any(uv>=1)) break;
            float h=depthAt(uv), gap=q.z-h;
            if (h>0 && gap>max(0.003,z*0.00015) && gap<max(0.04,settings.z*0.18)) {
                float2 edge=min(uv,1-uv);
                visibility=1-saturate(24*min(edge.x,edge.y))*0.9*(1-k/14.0);
                break;
            }
        }
    }
    if (balance.w == 2) return float4(visibility.xxx,1);
    return float4(max(0,color-sunLight.Load(int3(i.pos.xy,0)).rgb*(1-visibility)),1);
}
float4 Temporal(Input i) : SV_Target {
    float4 g=geometry.Load(int3(i.pos.xy,0));
    float2 old=i.uv+g.xy;
    float3 now=fetch(i.uv);
    if (settings.w<0.5 || g.w<=0 || g.z<=0 || any(old<=0) || any(old>=1)) return float4(now,g.w);
    float4 prev=history.SampleLevel(g_samp,old,0);
    if (abs(prev.w-g.z)>max(0.03,g.z*0.015)) return float4(now,g.w);
    float3 lo=now, hi=now;
    [unroll] for (int y=-1;y<=1;y++) [unroll] for (int x=-1;x<=1;x++) {
        float3 c=fetch(i.uv+float2(x,y)/g_screen.yx); lo=min(lo,c); hi=max(hi,c);
    }
    float weight=0.88*saturate(1-length(g.xy)*8);
    return float4(lerp(now,clamp(prev.rgb,lo,hi),weight),g.w);
}
float4 Bloom(Input i) : SV_Target {
    float3 sum=0;
    [unroll] for(int j=0;j<16;j++) {
        float angle=j*2.399963;
        float2 offset=float2(cos(angle),sin(angle))*(1+j*0.75)/g_screen.yx;
        sum+=max(0,fetch(i.uv+offset)-1/max(g_screen.z,0.001));
    }
    return float4(fetch(i.uv)+sum*(0.18/16),1);
}
float4 Display(Input i) : SV_Target {
    float3 c=fetch(i.uv);
    if (balance.w==1 || balance.w==2) return float4(c,1);
    if (balance.w==3) return float4(saturate(log2(max(c,0.0001))/16+0.5),1);
    if (balance.w==4) return float4(saturate(ambientLight.Load(int3(i.pos.xy,0)).rgb),1);
    if (balance.w==5) return float4(0.5+geometry.Load(int3(i.pos.xy,0)).xy*12,0,1);
    float3 mapped=toneMap(min(c*balance.rgb,65000));
    return float4(mapped,1);
}
