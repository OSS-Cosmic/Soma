// cSettings: registration, change masks and refused values.
#include "engine/Interface.h"
#include "engine/Settings.h"
#include "utest.h"

using namespace hpl;

UTEST(Settings, OneInstanceThroughInterface) {
  cSettings settings;
  Interface<cSettings>::Register(&settings);
  EXPECT_TRUE(Interface<cSettings>::Get() == &settings);
  EXPECT_TRUE(Interface<cSettings>::Get()->graphics.quality == cGraphicsQuality());
  EXPECT_EQ(Interface<cSettings>::Get()->graphics.renderScale, 1.0f);
  Interface<cSettings>::UnRegister(&settings);
  EXPECT_TRUE(Interface<cSettings>::Get() == nullptr);
}

UTEST(Settings, PublishReportsExactlyWhatChanged) {
  cSettings settings;
  int calls = 0;
  tSettingMask seen = 0;
  Event<cSettingsChange &>::Handler handler([&](cSettingsChange &change) {
    ++calls;
    seen = change.GetChanged();
  });
  handler.Connect(settings.OnChanged());

  settings.Publish();
  EXPECT_EQ(calls, 0);

  settings.sound.volume = 0.5f;
  settings.graphics.upscaler.provider = TemporalUpscalerProvider::Fsr;
  const cSettings::cResult result = settings.Publish();
  EXPECT_EQ(calls, 1);
  EXPECT_TRUE(seen == (eSetting_Volume | eSetting_Upscaler));
  EXPECT_TRUE(result.applied == seen);
  EXPECT_TRUE(result.rejected == 0);

  settings.Publish();
  EXPECT_EQ(calls, 1);
}

UTEST(Settings, RejectedValueGoesBackAndTheRestStays) {
  cSettings settings;
  settings.graphics.backend = eRendererBackend_Standard;
  settings.Publish();

  // Acts on the backend before the other subscriber refuses it.
  eRendererBackend active = eRendererBackend_Standard;
  Event<cSettingsChange &>::Handler acts([&](cSettingsChange &change) {
    if (change.Has(eSetting_RendererBackend))
      active = settings.graphics.backend;
  });
  acts.Connect(settings.OnChanged());
  Event<cSettingsChange &>::Handler refuses([&](cSettingsChange &change) {
    if (settings.graphics.backend == eRendererBackend_RayTraced)
      change.Reject(eSetting_RendererBackend | eSetting_Gamma); // gamma did not change
  });
  refuses.Connect(settings.OnChanged());

  settings.graphics.backend = eRendererBackend_RayTraced;
  settings.sound.volume = 0.25f;
  const cSettings::cResult result = settings.Publish();
  EXPECT_TRUE(result.rejected == eSetting_RendererBackend);
  EXPECT_TRUE(result.applied == eSetting_Volume);
  EXPECT_TRUE(settings.graphics.backend == eRendererBackend_Standard);
  EXPECT_TRUE(active == eRendererBackend_Standard);
  EXPECT_EQ(settings.sound.volume, 0.25f);

  // Nothing is left to publish.
  EXPECT_TRUE(settings.Publish().applied == 0);
}
