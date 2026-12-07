#pragma once
class UWidgetBlueprint;
namespace SettingsWidgetBuilder
{
    // Adds only the Settings host to an explicitly rebuilt menu; existing hosts are preserved.
    bool AttachToMenu(UWidgetBlueprint* Menu);
}
