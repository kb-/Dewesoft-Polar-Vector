#pragma once

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4239) // SDK Canvas declares temporary defaults for reference parameters.
#endif
#include "interface/plugin_base.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif
#include "polar_vector.hpp"

#include <mutex>

class PolarVectorWidget final : public Dewesoft::Widgets::Api::Widget {
  public:
    ~PolarVectorWidget() override;
    static void getPluginProperties(PluginProperties &properties);
    void start() override;
    void getDataRegion(T_RecordPosition &min, T_RecordPosition &max) override;
    void acceptInputSlots() override;
    void drawCanvasData(Dewesoft::Widgets::Api::DrawDataParams &params) override;
    void inputSlotConnected(InputSlot &) override;
    void inputSlotDisconnected(InputSlot &) override;
    void updateSetup(Setup &setup) override;
    void initVisualProperties(VCProperties &properties) override;
    void updateVisualProperties(VCProperties &properties) override;
    void visualPropertyChanged(std::string &group, VCProperty &property) override;
    void visualPropertyButtonClick(std::string &group, VCProperty &property, int button) override;
    void mouseDown(MouseButtonType button, Dewesoft::Widgets::Api::ShiftState &state, int x, int y) override;

  private:
    struct Settings {
        bool automatic = true;
        double manualRadius = 1.0;
        bool overrideColor = false;
        int arrowColor = 0;
        int thickness = 4;
    };

    IChannelPtr selectedChannel() const;
    Settings settingsSnapshot() const;
    void resetSource();
    void applyScaleSettings();
    void requestRefresh();
    void cancelRefresh();
    static void CALLBACK refreshTimer(HWND, UINT, UINT_PTR id, DWORD);

    // The host can draw on a separate thread. Never call back into Dewesoft while holding this lock.
    mutable std::mutex stateMutex_;
    polar_vector::RadialScale scale_;
    Settings settings_;
    const IChannel *source_ = nullptr;
    std::wstring recording_;
    bool wasAnalyzing_ = false;
    bool wasAcquiring_ = false;
    RECT radiusLabel_{};

    bool refreshing_ = false;
    UINT_PTR refreshTimerId_ = 0;
};
