#pragma once

#include "Framework/Framework.hpp"

// Little guy listens to the guitar inside Rocksmith 2014. The listening itself happens in LittleGuy.exe, a separate 64-bit program.
class LittleGuyMod final : public Framework::IMod {
public:
	MOD_ID(LittleGuyMod)
	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& context) const override;
	void OnInitialize(Framework::ModContext& context) override;
	void OnEnabled(Framework::ModContext& context) override;
	void OnDisabled(Framework::ModContext& context) override;
	void OnSettingsChanged(Framework::ModContext& context) override;
	void OnShutdown(Framework::ModContext& context) override;

private:
	void Apply(const Framework::ModContext& context);
	void DrawOverlay();
};
