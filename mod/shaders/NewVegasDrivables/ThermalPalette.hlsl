//black-hot terrain stays grey; the captured silhouette supplies the dark endpoint
float ThermalLevel(float scene, float body, float glow, bool blackHot)
{
	if (blackHot) {
		float background = 0.58f - 0.24f * scene;
		float halo = min(background, 0.58f - 0.56f * glow);
		return halo + (0.015f - halo) * body;
	}
	float background = max(scene, glow * 0.75f);
	return background + (1.0f - background) * body;
}
