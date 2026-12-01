//rain on the glass in front of the driver. SceneTex is the finished frame, every drop
//is a small lens that shows it turned over. edits reload live.

texture SceneTex;

sampler2D SceneS = sampler_state {
	Texture = <SceneTex>;
	MinFilter = LINEAR; MagFilter = LINEAR; MipFilter = NONE;
	AddressU = CLAMP; AddressV = CLAMP;
};

//x how wet the glass is, y seconds, z how far the running drops have run, w air 0 still to 1 blown
float4 RainParams;
//x the side of a running drop its track lies on and how long, -1 to 1
float4 RainFlow;
//x width, y height, z 1/width, w 1/height
float4 RainRes;

//still drops to a screen height, and the share of their cells that hold one on soaked glass
static const float kBeadCells = 24.0;
static const float kBeadCover = 0.5;
//the larger, sparser still drops
static const float kBlobCells = 10.0;
static const float kBlobCover = 0.3;
//running drops: columns to a screen height, rows to a screen height, share of cells filled
static const float kRunColumns = 13.0;
static const float kRunRows = 2.2;
static const float kRunCover = 0.55;
//radius of a running drop in screen heights, least and the spread above it
static const float kRunSize = 0.010;
static const float kRunSpread = 0.008;
//longest track a running drop leaves, in screen heights, under 0.18 so it stays in its cell
static const float kTrack = 0.17;
//how hard a drop bends the view: 1 leaves it alone, 2 turns it over at full size
static const float kLens = 1.9;
//how hard the wet track bends it
static const float kTrackLens = 1.3;
//how much light a drop catches from the small picture of the whole view it holds, which is what shows it at night
static const float kWide = 0.6;
//dark crown and bright foot of a drop, and the light and dark edges of a track
static const float kShade = 0.25;

struct VS_IN { float3 pos : POSITION; float2 uv : TEXCOORD0; };
struct VS_OUT { float4 pos : POSITION; float2 uv : TEXCOORD0; };

VS_OUT VS(VS_IN i)
{
	VS_OUT o;
	o.pos = float4(i.pos.xy, 0.0, 1.0);
	o.uv = i.uv + 0.5 * RainRes.zw;
	return o;
}

float3 hash3(float2 p)
{
	float3 q = float3(dot(p, float2(127.1, 311.7)), dot(p, float2(269.5, 183.3)), dot(p, float2(419.2, 371.9)));
	return frac(sin(q) * 43758.5453);
}

//still drops, one to a cell: each swells, sits, dries and lands again somewhere else.
//xy is the bend in screen heights, z the drop, w its shading, lens where in the drop the pixel sits
float4 Beads(float2 p, float cells, float cover, float t, inout float2 lens)
{
	float2 g = p * cells;
	float2 id = floor(g);
	float3 n = hash3(id);
	float clock = t * (0.03 + 0.05 * n.z) + n.x * 9.0;
	float age = frac(clock);
	float3 m = hash3(id + floor(clock) * 17.0);
	float size = (0.10 + 0.17 * m.z) * smoothstep(0.0, 0.03, age) * (1.0 - smoothstep(0.8, 1.0, age));
	size *= saturate((cover - n.y) / 0.12);
	float2 d = frac(g) - 0.5 - (m.xy - 0.5) * 0.5;
	float2 unit = d / max(size, 0.0001);
	float r = length(unit);
	float body = 1.0 - smoothstep(0.7, 1.0, r);
	lens += unit * body;
	return float4(-d * body * (kLens - 1.0) / cells, body, unit.y * r * body);
}

//running drops, one to a tall cell: the column slides with the run, the drop keeps to a
//path that wanders over the glass and leaves a wet track on the side it came from
float4 Runners(float2 p, float run, float cover, float track, inout float2 lens)
{
	float gx = p.x * kRunColumns;
	float column = floor(gx);
	float3 c = hash3(float2(column, 3.0));
	float slide = run * (0.6 + 0.8 * c.x);
	//stick and slip
	slide += 0.05 * sin(6.2832 * (slide * 1.3 + c.y));
	float gy = p.y * kRunRows - slide + c.z * 7.0;
	float3 n = hash3(float2(column, floor(gy)));
	float path = (c.y - 0.5) * 0.4 + 0.13 * sin(p.y * 19.0 + column * 2.4) + 0.05 * sin(p.y * 47.0 + column);
	float2 d = float2((frac(gx) - 0.5 - path) / kRunColumns, (frac(gy) - 0.5 - (n.x - 0.5) * 0.2) / kRunRows);
	float present = saturate((cover - n.y) / 0.12);
	float size = (kRunSize + kRunSpread * n.z) * present;
	float2 unit = d * float2(1.0, 0.8) / max(size, 0.0001);
	float r = length(unit);
	float body = 1.0 - smoothstep(0.7, 1.0, r);
	//behind the drop is against the way it runs
	float reach = kTrack * abs(track);
	float behind = -d.y * sign(track);
	float along = saturate(behind / max(reach, 0.0001));
	float width = size * lerp(0.75, 0.2, along);
	float across = d.x / max(width, 0.0001);
	float wake = step(0.0, behind) * (1.0 - smoothstep(0.5, 1.0, along)) * (1.0 - smoothstep(0.5, 1.0, abs(across)));
	wake *= step(0.0001, reach) * present * (1.0 - body);
	float2 bend = -d * body * (kLens - 1.0) + float2(-d.x * wake * kTrackLens, 0.0);
	lens += unit * body;
	return float4(bend, body, unit.y * r * body + across * wake * 0.35);
}

float4 PS(VS_OUT i) : COLOR
{
	float wet = RainParams.x;
	float air = RainParams.w;
	//screen heights, square whatever the shape of the screen
	float2 p = float2(i.uv.x * RainRes.x * RainRes.w, i.uv.y);
	//moving air strips the still drops and feeds the running ones
	float2 lens = 0;
	float4 beads = Beads(p, kBeadCells, wet * kBeadCover * (1.0 - 0.5 * air), RainParams.y, lens);
	float4 blobs = Beads(p + 3.7, kBlobCells, wet * kBlobCover * (1.0 - 0.7 * air), RainParams.y * 0.7, lens);
	float4 runs = Runners(p, RainParams.z, wet * kRunCover * (0.6 + 0.4 * air), RainFlow.x, lens);
	float2 bend = beads.xy + blobs.xy + runs.xy;
	float shade = beads.w + blobs.w + runs.w;
	float body = saturate(max(max(beads.z, blobs.z), runs.z));
	float2 uv = i.uv + bend * float2(RainRes.y * RainRes.z, 1.0);
	float3 scene = tex2D(SceneS, uv).rgb;
	//a drop is a lens with the whole view in it upside down, the sky and the lamps in its foot.
	//only what is brighter than the glass behind is kept, a drop never reads as a dark blot
	float3 wide = tex2D(SceneS, 0.5 - clamp(lens, -1.0, 1.0) * 0.46).rgb;
	scene += kWide * body * max(wide - scene, 0.0);
	scene *= 1.0 + kShade * clamp(shade, -1.0, 1.0);
	return float4(scene, 1.0);
}

technique GlassRain
{
	pass P0
	{
		VertexShader = compile vs_3_0 VS();
		PixelShader = compile ps_3_0 PS();
	}
}
