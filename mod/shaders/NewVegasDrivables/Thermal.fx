//flir pass for the drivables flight shell. SceneTex is the finished frame, HeatTex the
//vats highlight target holding every warm body as a silhouette. edits reload live.

texture SceneTex;
texture HeatTex;
float HeatAvailable;

#include "ThermalPalette.hlsl"

sampler2D SceneS = sampler_state {
	Texture = <SceneTex>;
	MinFilter = LINEAR; MagFilter = LINEAR; MipFilter = NONE;
	AddressU = CLAMP; AddressV = CLAMP;
};
sampler2D HeatS = sampler_state {
	Texture = <HeatTex>;
	MinFilter = LINEAR; MagFilter = LINEAR; MipFilter = NONE;
	AddressU = CLAMP; AddressV = CLAMP;
};

//x black hot, y time, z fire wash, w lock pulse
float4 ThermalParams;
//x width, y height, z 1/width, w 1/height
float4 ThermalRes;

struct VS_IN { float3 pos : POSITION; float2 uv : TEXCOORD0; };
struct VS_OUT { float4 pos : POSITION; float2 uv : TEXCOORD0; };

VS_OUT VS(VS_IN i)
{
	VS_OUT o;
	o.pos = float4(i.pos.xy, 0.0, 1.0);
	o.uv = i.uv + 0.5 * ThermalRes.zw;
	return o;
}

float hash(float2 p)
{
	return frac(sin(dot(p, float2(12.9898, 78.233))) * 43758.5453);
}

float heatAt(float2 uv)
{
	return dot(tex2Dlod(HeatS, float4(uv, 0, 0)).rgb, float3(0.333, 0.333, 0.333));
}

//wide soft bloom of the mask, the hot bodies bleed into their surroundings
float heatGlow(float2 uv)
{
	float2 px = ThermalRes.zw;
	float g = 0.0;
	[unroll] for (int y = -2; y <= 2; y++)
		[unroll] for (int x = -2; x <= 2; x++)
			g += heatAt(uv + float2(x, y) * px * 3.0);
	return g / 25.0;
}

float4 PS(VS_OUT i) : COLOR
{
	float3 scene = tex2D(SceneS, i.uv).rgb;
	float lum = dot(scene, float3(0.299, 0.587, 0.114));
	//sensor curve: crushed blacks, lifted mids, hard knee toward white
	float v = saturate((lum - 0.04) / 0.62);
	v = pow(v, 1.3);
	float body = 0;
	float glow = 0;
	[branch] if (HeatAvailable > 0.5) {
		body = saturate(heatAt(i.uv) * 3.0);
		glow = saturate(heatGlow(i.uv));
	}
	v = ThermalLevel(v, body, glow, ThermalParams.x > 0.5);
	//tube grain and scan lines
	float grain = hash(i.uv * ThermalRes.xy + ThermalParams.y * 37.0) - 0.5;
	v += grain * 0.07;
	v *= 0.95 + 0.05 * sin(i.uv.y * ThermalRes.y * 3.14159);
	//lens falloff
	float2 d = i.uv - 0.5;
	v *= 1.0 - dot(d, d) * 0.85;
	//muzzle wash
	v = saturate(v + ThermalParams.z * 0.6);
	float3 col = saturate(v) * float3(0.93, 0.97, 1.0);
	return float4(col, 1.0);
}

technique Thermal
{
	pass P0
	{
		VertexShader = compile vs_3_0 VS();
		PixelShader = compile ps_3_0 PS();
	}
}
