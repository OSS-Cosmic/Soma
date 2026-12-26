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
  settings.graphics.upscaler.provider = TemporalUpscalerProvider::Off;
  settings.Publish();

  // Acts on the upscaler before the other subscriber refuses it.
  TemporalUpscalerProvider active = TemporalUpscalerProvider::Off;
  Event<cSettingsChange &>::Handler acts([&](cSettingsChange &change) {
    if (change.Has(eSetting_Upscaler))
      active = settings.graphics.upscaler.provider;
  });
  acts.Connect(settings.OnChanged());
  Event<cSettingsChange &>::Handler refuses([&](cSettingsChange &change) {
    if (settings.graphics.upscaler.provider == TemporalUpscalerProvider::Fsr)
      change.Reject(eSetting_Upscaler | eSetting_Gamma); // gamma did not change
  });
  refuses.Connect(settings.OnChanged());

  settings.graphics.upscaler.provider = TemporalUpscalerProvider::Fsr;
  settings.sound.volume = 0.25f;
  const cSettings::cResult result = settings.Publish();
  EXPECT_TRUE(result.rejected == eSetting_Upscaler);
  EXPECT_TRUE(result.applied == eSetting_Volume);
  EXPECT_TRUE(settings.graphics.upscaler.provider == TemporalUpscalerProvider::Off);
  EXPECT_TRUE(active == TemporalUpscalerProvider::Off);
  EXPECT_EQ(settings.sound.volume, 0.25f);

  // Nothing is left to publish.
  EXPECT_TRUE(settings.Publish().applied == 0);
}
