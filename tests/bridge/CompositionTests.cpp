// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The camera and the lights of the composition, from the mini host's suites to the effect's pre-render.
#include "Scripted.hpp"

namespace {

using namespace scripted;
using aegrip::CompositionCamera;
using aegrip::CompositionLight;
using aegrip::CompositionLightKind;

/*! Moves along x by a pixel a second. */
A_Matrix4 moving(double seconds)
{
	A_Matrix4 matrix{};
	matrix.mat[0][0] = matrix.mat[1][1] = matrix.mat[2][2] = matrix.mat[3][3] = 1;
	matrix.mat[3][0] = seconds;
	matrix.mat[3][1] = 15;
	matrix.mat[3][2] = -100;
	return matrix;
}

class CompositionReading : public Bridge {
protected:
	/*! Loads an effect that reads the composition a second after the frame. */
	void read(bool isDeclared, Options options = {})
	{
		script.describe = [isDeclared](aegrip::EffectDescriptor& descriptor) { descriptor.readsCamera = descriptor.readsLights = isDeclared; };
		script.pre = [this](const Everything&, PreRender& pre) {
			const HostTime later(1, 1);
			camera = pre.camera(later);
			lights = pre.lights(later);
			pre.request(Everything::kInput, pre.requested());
			pre.resultFrom(Everything::kInput);
			return Error::none();
		};
		ASSERT_EQ(load(std::move(options)), PF_Err_NONE) << plugin->message;
		effect = std::make_unique<AppliedEffect>(*plugin, layer());
	}
	void TearDown() override
	{
		effect.reset();
		Bridge::TearDown();
	}
	std::optional<CompositionCamera> camera;
	std::vector<CompositionLight> lights;
	std::unique_ptr<AppliedEffect> effect;
};

}  // namespace

TEST_F(CompositionReading, AnEffectReadsTheCameraAndTheLightsAtTheCompositionsTime)
{
	read(true);
	EXPECT_TRUE(has(plugin->flags2, PF_OutFlag2_I_USE_3D_CAMERA));
	EXPECT_TRUE(has(plugin->flags2, PF_OutFlag2_I_USE_3D_LIGHTS));
	Composition& composition = effect->state.composition;
	composition.layerStart = 4;
	composition.camera = CompositionLayer{AEGP_ObjectType_CAMERA, AEGP_LightType_NONE, &moving};
	CompositionLayer spot{AEGP_ObjectType_LIGHT, AEGP_LightType_SPOT, &moving, true, {1, 0.25, 0.5, 0.75}, 150, 60, 25};
	CompositionLayer dark = spot;
	dark.on = false;
	const CompositionLayer sky{AEGP_ObjectType_LIGHT, AEGP_LightType_ENVIRONMENT, &moving};
	const CompositionLayer ambient{AEGP_ObjectType_LIGHT, AEGP_LightType_AMBIENT, {}};
	const CompositionLayer picture{AEGP_ObjectType_AV, AEGP_LightType_NONE, {}};
	composition.layers = {picture, spot, dark, sky, ambient};
	ASSERT_EQ(effect->render().error, PF_Err_NONE) << effect->message;

	ASSERT_TRUE(camera.has_value());
	EXPECT_NEAR(camera->toWorld[3][0], 5, 1e-6) << "the layer starts at 4 seconds";
	EXPECT_EQ(camera->toWorld[3][2], -100);
	EXPECT_EQ(camera->distanceToImagePlane, 100);
	EXPECT_EQ(camera->imageWidth, 40);
	EXPECT_EQ(camera->imageHeight, 30);
	ASSERT_EQ(lights.size(), 2u);
	EXPECT_EQ(lights[0].kind, CompositionLightKind::Spot);
	EXPECT_EQ(lights[0].color, (aegrip::RGB{0.25, 0.5, 0.75}));
	EXPECT_EQ(lights[0].intensity, 1.5);
	EXPECT_EQ(lights[0].coneAngle, 60);
	EXPECT_EQ(lights[0].coneFeather, 0.25);
	EXPECT_NEAR(lights[0].toWorld[3][0], 5, 1e-6);
	EXPECT_EQ(lights[1].kind, CompositionLightKind::Ambient);
}

TEST_F(CompositionReading, ACompositionWithoutThemGivesNone)
{
	read(true);
	ASSERT_EQ(effect->render().error, PF_Err_NONE) << effect->message;
	EXPECT_FALSE(camera.has_value());
	EXPECT_TRUE(lights.empty());
}

TEST_F(CompositionReading, AnEffectThatDoesNotDeclareTheReadingFails)
{
	read(false);
	EXPECT_FALSE(has(plugin->flags2, PF_OutFlag2_I_USE_3D_CAMERA));
	const Rendered frame = effect->render();
	EXPECT_NE(frame.preRenderError, PF_Err_NONE);
}

TEST_F(CompositionReading, AHostWithoutTheSuitesFailsTheFrame)
{
	Options options;
	options.missingSuites = {kAEGPLightSuite};
	read(true, std::move(options));
	effect->state.composition.layers = {CompositionLayer{AEGP_ObjectType_LIGHT, AEGP_LightType_AMBIENT, {}}};
	EXPECT_NE(effect->render().preRenderError, PF_Err_NONE);
}
