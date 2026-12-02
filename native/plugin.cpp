#include "StdAfx.h"
#include "plugin.h"

#include "dcomlib/dcom_utils/enums.h"

#include <cstring>
#include <cwchar>
#include <iomanip>
#include <iterator>
#include <locale>
#include <sstream>
#include <unordered_map>
#include <vector>

namespace dcom = Dewesoft::Utils::Dcom::Utils;
namespace pv = polar_vector;

namespace {

// SetTimer callbacks and the property editor run on the same host UI thread.
thread_local std::unordered_map<UINT_PTR, PolarVectorWidget *> pendingRefreshes;

bool accepts(const IChannelPtr &channel) {
    if (!channel || channel->ArrayChannel == VARIANT_TRUE || channel->ArraySize != 1)
        return false;
    const auto type = static_cast<dcom::ChannelDataType>(channel->DataType);
    return type == dcom::ChannelDataType::ComplexSingle || type == dcom::ChannelDataType::ComplexDouble;
}

// Debug-only diagnostics: consecutive identical failures are limited to once per second.
// Do not make additional SDK calls solely to populate a diagnostic in the draw callback.
void traceSample(const wchar_t *reason, long a = 0, long b = 0, long c = 0, double x = 0,
                 double y = 0, double z = 0) {
#ifdef _DEBUG
    static thread_local const wchar_t *previous = nullptr;
    static thread_local DWORD last = 0;
    const DWORD now = GetTickCount();
    if (previous && std::wcscmp(previous, reason) == 0 && now - last < 1000)
        return;
    previous = reason;
    last = now;
    wchar_t line[512]{};
    swprintf_s(line, L"PV_SAMPLE %ls a=%ld b=%ld c=%ld x=%.12g y=%.12g z=%.12g\n", reason, a, b, c,
               x, y, z);
    OutputDebugStringW(line);
#else
    (void)reason;
    (void)a;
    (void)b;
    (void)c;
    (void)x;
    (void)y;
    (void)z;
#endif
}

std::optional<pv::PolarValue> rejectSample(const wchar_t *reason, long a = 0, long b = 0, long c = 0,
                                           double x = 0, double y = 0, double z = 0) {
    traceSample(reason, a, b, c, x, y, z);
    return std::nullopt;
}

std::optional<pv::PolarValue> readPair(const IChannelPtr &channel, long start) {
    const auto values = channel->GetScaledDataDoubleEx(start, 1);
    if (values.vt != (VT_ARRAY | VT_R8) || !values.parray)
        return rejectSample(L"pair variant type / copy start", values.vt, start);
    const auto dimensions = SafeArrayGetDim(values.parray);
    if (dimensions != 1)
        return rejectSample(L"pair dimensions / copy start", static_cast<long>(dimensions), start);
    long first = 0;
    long last = 0;
    const auto lowerResult = SafeArrayGetLBound(values.parray, 1, &first);
    const auto upperResult = SafeArrayGetUBound(values.parray, 1, &last);
    if (FAILED(lowerResult) || FAILED(upperResult))
        return rejectSample(L"pair bounds HRESULTs / copy start", lowerResult, upperResult, start);
    if (static_cast<long long>(last) - first != 1)
        return rejectSample(L"pair element bounds / copy start", first, last, start);
    double real = 0;
    double imaginary = 0;
    const auto realResult = SafeArrayGetElement(values.parray, &first, &real);
    const auto imaginaryResult = SafeArrayGetElement(values.parray, &last, &imaginary);
    if (FAILED(realResult) || FAILED(imaginaryResult))
        return rejectSample(L"pair read HRESULTs / copy start", realResult, imaginaryResult, start);
    const auto value = pv::to_polar(real, imaginary);
    if (!value)
        return rejectSample(L"invalid complex pair / copy start", start, 0, 0, real, imaginary);
    return value;
}

std::optional<pv::PolarValue> sample(const IVCContextPtr &context, const IDataPtr &data,
                                     const IChannelPtr &channel, bool analyzing, bool acquiring) {
    // Dewesoft can wait for this draw callback while holding its display lock.
    // Read both components with a single SDK buffer copy instead of taking that lock.
    if (!context || !data)
        return rejectSample(L"missing display context or data");
    if (!accepts(channel))
        return rejectSample(L"missing or incompatible complex scalar");
    if (channel->Used != VARIANT_TRUE)
        return rejectSample(L"channel not used");
    if (channel->IsSingleValue == VARIANT_TRUE)
        return readPair(channel, 0);

    const long count = channel->DBDataSize;
    const long capacity = channel->DBBufSize;
    const long next = channel->DBPos;
    const pv::DirectBuffer buffer(count, capacity, next);
    if (!buffer.valid())
        return rejectSample(L"invalid buffer count / capacity / next", count, capacity, next);
    if (!analyzing && acquiring)
        return readPair(channel, buffer.copy_start(buffer.count() - 1));
    if (!analyzing)
        return rejectSample(L"neither Analyze nor Measure");
    if (channel->Stored != VARIANT_TRUE)
        return rejectSample(L"Analyze channel not stored");

    const double cursor = data->CurrentPosD;
    const auto block = data->Samples;
    const double rate = data->SampleRateEx;
    if (!std::isfinite(cursor) || block <= 0 || !std::isfinite(rate) || rate <= 0)
        return rejectSample(L"invalid cursor / acquisition rate / block", block, 0, 0, cursor, rate);
    const double start = static_cast<double>(channel->DStartDataAvail) * block / rate;
    const double end =
        (static_cast<double>(channel->DStopDataAvail) * block + channel->DStopDataAvailDir) / rate;
    if (cursor < start || cursor >= end)
        return rejectSample(L"cursor outside available range (x=cursor y=start z=end)", 0, 0, 0, cursor,
                            start, end);

    // Ask the host for the sample at its shared cursor for either timebase.
    // Do not infer the cursor index from DBTimeStamp or impose an additional resident timestamp range.
    // The physical-index contract is established for sync; async still requires host acceptance.
    const long position = context->GetCurrentSamplePosition(channel);
    const auto copyStart = buffer.cursor_copy_start(position);
    if (!copyStart)
        return rejectSample(L"native cursor position / count / next", position, count, next, cursor,
                            static_cast<double>(capacity));
    const auto value = readPair(channel, *copyStart);
#ifdef _DEBUG
    if (value && channel->Async == VARIANT_TRUE)
        traceSample(L"async native cursor position / copy start / count", position, *copyStart, count,
                    cursor, value->magnitude);
#endif
    return value;
}

struct RefreshGuard {
    explicit RefreshGuard(bool &flag) : flag_(flag), previous_(flag) { flag_ = true; }
    ~RefreshGuard() { flag_ = previous_; }
    bool &flag_;
    bool previous_;
};

std::wstring number(double value, int precision = 5) {
    std::wostringstream output;
    output.imbue(std::locale::classic());
    output << std::setprecision(precision) << value;
    return output.str();
}

UINT windowDpi(const IAppPtr &app) {
    using GetDpi = UINT(WINAPI *)(HWND);
    const auto user32 = GetModuleHandleW(L"user32.dll");
    const auto proc = user32 ? GetProcAddress(user32, "GetDpiForWindow") : nullptr;
    if (!proc || !app)
        return 96;
    GetDpi getDpi = nullptr;
    static_assert(sizeof(getDpi) == sizeof(proc));
    std::memcpy(&getDpi, &proc, sizeof(getDpi));
    const auto window =
        reinterpret_cast<HWND>(static_cast<ULONG_PTR>(static_cast<ULONG>(app->MainWindowHandle)));
    const auto dpi = getDpi(window);
    return dpi ? dpi : 96;
}

} // namespace

PolarVectorWidget::~PolarVectorWidget() { cancelRefresh(); }

void PolarVectorWidget::getPluginProperties(PluginProperties &props) {
    props.name = "PolarVector";
    props.vendor = "PolarVector";
    props.description = "Display a complex scalar on a polar grid";
    props.keywords = "polar complex phasor";
    props.maxAllowedInputChannels = 1;
    props.width = 380;
    props.height = 380;
    props.extendOnAdd = false;
    props.hasUnifiedProperties = true;
    props.supportsFreezeMode = false;
}

void PolarVectorWidget::acceptInputSlots() {
    auto slot = getInputSlots().addSlot();
    slot.setName(L"Complex scalar");
    slot.setOnAcceptChannel([](const IInputSlotPtr &, const IInputChPtr &input) {
        try {
            return input && accepts(input->Ch);
        } catch (const _com_error &) {
            return false;
        }
    });
    slot.setOnAcceptGroup([](const IInputSlotPtr &, const IInputGroupPtr &) { return false; });
}

IChannelPtr PolarVectorWidget::selectedChannel() const {
    auto channels = getInputChannels();
    return channels.getCount() == 1 ? channels[0].DCOMChannel() : IChannelPtr{};
}

void PolarVectorWidget::getDataRegion(T_RecordPosition &min, T_RecordPosition &max) {
    // Keep the template's region for synchronous channels and as the forward boundary.
    Widget::getDataRegion(min, max);
    try {
        const auto app = getDewesoftApp();
        const auto data = app ? app->Data : IDataPtr{};
        if (!data || data->AnalyseMode != VARIANT_TRUE)
            return;
        const auto channel = selectedChannel();
        if (!accepts(channel) || channel->Async != VARIANT_TRUE || channel->IsSingleValue == VARIANT_TRUE)
            return;
        const long block = data->Samples;
        const double rate = data->SampleRateEx;
        if (block <= 0 || !std::isfinite(rate) || rate <= 0)
            return;
        const auto absolute = [block](const T_RecordPosition &position) {
            return static_cast<std::int64_t>(position.Mid) * block + position.Dir;
        };
        const auto cursor = absolute(data->CurrentPos);
        const auto first = absolute(data->FirstTimeStamp);
        const double expected = channel->ExpectedAsyncRate;
        const auto start = pv::async_region_start(first, cursor, absolute(min), rate, expected);
        if (start > absolute(max))
            return;

        // Host positions use an acquisition block and sample offset within the block.
        auto mid = start / block;
        auto dir = start % block;
        if (dir < 0) {
            --mid;
            dir += block;
        }
        if (mid < (std::numeric_limits<long>::min)() || mid > (std::numeric_limits<long>::max)())
            return;
        min.Mid = static_cast<long>(mid);
        min.Dir = static_cast<long>(dir);
#ifdef _DEBUG
        static thread_local bool logged = false;
        static thread_local DWORD last = 0;
        const DWORD now = GetTickCount();
        if (!logged || now - last >= 1000) {
            logged = true;
            last = now;
            wchar_t line[256]{};
            swprintf_s(line, L"PV_REGION async cursor=%.12g start=%.12g end=%.12g expectedHz=%.12g\n",
                       static_cast<double>(cursor) / rate, static_cast<double>(start) / rate,
                       static_cast<double>(absolute(max)) / rate, expected);
            OutputDebugStringW(line);
        }
#endif
    } catch (const _com_error &error) {
        traceSample(L"data region COM HRESULT", error.Error());
    }
}

void PolarVectorWidget::start() { resetSource(); }
void PolarVectorWidget::inputSlotConnected(InputSlot &) { resetSource(); }
void PolarVectorWidget::inputSlotDisconnected(InputSlot &) { resetSource(); }

void PolarVectorWidget::resetSource() {
    const std::lock_guard lock(stateMutex_);
    source_ = nullptr;
    scale_.reset();
}

PolarVectorWidget::Settings PolarVectorWidget::settingsSnapshot() const {
    const std::lock_guard lock(stateMutex_);
    return settings_;
}

void PolarVectorWidget::applyScaleSettings() {
    if (settings_.automatic) {
        scale_.set_automatic();
        scale_.reset();
    } else {
        scale_.set_manual(settings_.manualRadius);
    }
}

void PolarVectorWidget::updateSetup(Setup &setup) {
    auto settings = settingsSnapshot();
    setup.update("autoScale", settings.automatic, true);
    setup.update("maximumRadius", settings.manualRadius, 1.0);
    setup.update("overrideArrowColor", settings.overrideColor, false);
    setup.update("arrowColor", settings.arrowColor, 0);
    setup.update("arrowThickness", settings.thickness, 4);
    if (!setup.isWrite()) {
        if (!std::isfinite(settings.manualRadius) || settings.manualRadius <= 0)
            settings.manualRadius = 1.0;
        settings.thickness = std::clamp(settings.thickness, 1, 20);
        const std::lock_guard lock(stateMutex_);
        settings_ = settings;
        applyScaleSettings();
        source_ = nullptr;
        scale_.reset();
    }
}

void PolarVectorWidget::initVisualProperties(VCProperties &props) {
    auto scaling = props.addOrFindGroup("Scaling");
    scaling.setName(L"Scaling");
    scaling.addCheckBoxProperty("AutoScale", L"Auto scale");
    scaling.addFloatProperty("MaximumRadius", L"Maximum radius");
    scaling.addLabelProperty("ResetScale", L"Reset scale").addButton(L"Reset radial scale", "REFRESH");

    auto coloring = props.addOrFindGroup("Coloring");
    coloring.setName(L"Coloring");
    coloring.addColorProperty("ArrowColor", L"Arrow color");
    coloring.addLabelProperty("ResetColor", L"Use channel color").addButton(L"Use channel color", "REFRESH");

    auto appearance = props.addOrFindGroup("Appearance");
    appearance.setName(L"Appearance");
    auto thickness = appearance.addIntegerProperty("Thickness", L"Arrow thickness");
    thickness.setMinValue(1);
    thickness.setMaxValue(20);
    thickness.setValue(settingsSnapshot().thickness);
}

void PolarVectorWidget::updateVisualProperties(VCProperties &props) {
    RefreshGuard guard(refreshing_);
    const auto settings = settingsSnapshot();
    auto scaling = props.findGroup("Scaling");
    IntegerVCProperty(props.findGroup("Appearance").findProperty("Thickness")).setValue(settings.thickness);
    CheckBoxVCProperty(scaling.findProperty("AutoScale")).setChecked(settings.automatic);
    FloatVCProperty radius(scaling.findProperty("MaximumRadius"));
    radius.setValue(settings.manualRadius);
    radius.setEnabled(!settings.automatic);
    ColorVCProperty color(props.findGroup("Coloring").findProperty("ArrowColor"));
    auto channel = selectedChannel();
    color.setEnabled(settings.overrideColor || channel != nullptr);
    if (settings.overrideColor || channel)
        color.setColor(static_cast<dcom::Color>(settings.overrideColor ? settings.arrowColor
                                                                       : channel->MainDisplayColor));
}

void PolarVectorWidget::requestRefresh() {
    if (refreshTimerId_ != 0)
        return;
    refreshTimerId_ = SetTimer(nullptr, 0, 50, refreshTimer);
    if (refreshTimerId_ != 0)
        pendingRefreshes.emplace(refreshTimerId_, this);
}

void PolarVectorWidget::cancelRefresh() {
    if (refreshTimerId_ == 0)
        return;
    KillTimer(nullptr, refreshTimerId_);
    pendingRefreshes.erase(refreshTimerId_);
    refreshTimerId_ = 0;
}

void CALLBACK PolarVectorWidget::refreshTimer(HWND, UINT, UINT_PTR id, DWORD) {
    const auto entry = pendingRefreshes.find(id);
    if (entry == pendingRefreshes.end())
        return;
    auto &widget = *entry->second;
    wchar_t focusClass[128]{};
    const int length = GetClassNameW(GetFocus(), focusClass, static_cast<int>(std::size(focusClass)));
    if (length > 0)
        CharLowerBuffW(focusClass, static_cast<DWORD>(length));
    // Refreshing can replace the editor. Wait until it has finished handling input.
    if (widget.refreshing_ || GetCapture() || std::wcsstr(focusClass, L"edit") ||
        std::wcsstr(focusClass, L"memo"))
        return;
    widget.cancelRefresh();
    try {
        if (auto context = widget.getDewesoftContext()) {
            RefreshGuard guard(widget.refreshing_);
            context->raw_RefreshVisualProperties();
            context->raw_Repaint();
        }
    } catch (const _com_error &) {
        // The host may have closed the visual control while processing the timer.
    }
}

void PolarVectorWidget::visualPropertyChanged(std::string &, VCProperty &property) {
    if (refreshing_)
        return;
    const auto name = property.getId();
    if (name == "AutoScale") {
        const bool automatic = CheckBoxVCProperty(property).getChecked();
        {
            const std::lock_guard lock(stateMutex_);
            settings_.automatic = automatic;
            applyScaleSettings();
        }
        requestRefresh();
    } else if (name == "MaximumRadius") {
        const double maximum = FloatVCProperty(property).getValue();
        bool refresh = false;
        {
            const std::lock_guard lock(stateMutex_);
            if (!settings_.automatic) {
                if (scale_.set_manual(maximum))
                    settings_.manualRadius = maximum;
                else
                    refresh = true;
            }
        }
        if (refresh)
            requestRefresh();
    } else if (name == "ArrowColor") {
        const auto color = static_cast<int>(ColorVCProperty(property).getColor());
        const std::lock_guard lock(stateMutex_);
        settings_.arrowColor = color;
        settings_.overrideColor = true;
    } else if (name == "Thickness") {
        const auto thickness = std::clamp(IntegerVCProperty(property).getValue(), 1, 20);
        const std::lock_guard lock(stateMutex_);
        settings_.thickness = thickness;
    }
    if (auto context = getDewesoftContext())
        context->raw_Repaint();
}

void PolarVectorWidget::visualPropertyButtonClick(std::string &, VCProperty &property, int) {
    const auto name = property.getId();
    if (name == "ResetScale") {
        const std::lock_guard lock(stateMutex_);
        settings_.automatic = true;
        settings_.manualRadius = 1.0;
        applyScaleSettings();
    } else if (name == "ResetColor") {
        const std::lock_guard lock(stateMutex_);
        settings_.overrideColor = false;
    }
    requestRefresh();
}

void PolarVectorWidget::mouseDown(MouseButtonType button, ShiftState &state, int x, int y) {
    const POINT click{x, y};
    if (button != MouseButtonType::LeftButtonPressed || !state.mouseDoubleClicked)
        return;
    double previousMaximum = 0;
    {
        const std::lock_guard lock(stateMutex_);
        if (!PtInRect(&radiusLabel_, click))
            return;
        previousMaximum = scale_.maximum();
    }
    auto input = number(previousMaximum, 17);
    if (!showInputField(x, y, input))
        return;
    std::wistringstream parser(input);
    parser.imbue(std::locale::classic());
    double maximum = 0;
    if ((parser >> maximum) && (parser >> std::ws).eof()) {
        {
            const std::lock_guard lock(stateMutex_);
            if (!scale_.set_manual(maximum))
                return;
            settings_.manualRadius = maximum;
            settings_.automatic = false;
        }
        requestRefresh();
    }
}

void PolarVectorWidget::drawCanvasData(DrawDataParams &params) {
    std::optional<pv::PolarValue> value;
    std::wstring unit;
    auto arrowColor = params.colorPalette.fontColor;
    UINT dpi = 96;
    IChannelPtr channel;
    bool analyzing = false;
    bool acquiring = false;
    std::wstring recording;
    try {
        channel = selectedChannel();
        const auto app = getDewesoftApp();
        const auto data = app ? app->Data : IDataPtr{};
        if (data) {
            analyzing = data->AnalyseMode == VARIANT_TRUE;
            acquiring = app->Acquiring == VARIANT_TRUE;
            if (analyzing) {
                const auto engine = app->LoadEngine;
                if (engine && engine->FileOpened == VARIANT_TRUE) {
                    const auto name = engine->FileName;
                    if (const auto *path = static_cast<const wchar_t *>(name))
                        recording = path;
                }
            }
            if (accepts(channel)) {
                const auto channelUnit = channel->Unit_;
                if (const auto *text = static_cast<const wchar_t *>(channelUnit))
                    unit = text;
                arrowColor = static_cast<dcom::Color>(channel->MainDisplayColor);
                value = sample(getDewesoftContext(), data, channel, analyzing, acquiring);
            }
        }
        dpi = windowDpi(app);
    } catch (const _com_error &error) {
        traceSample(L"draw/sample COM HRESULT", error.Error());
        value.reset();
    }
    double maximum = 1.0;
    int arrowThickness = 4;
    {
        const std::lock_guard lock(stateMutex_);
        radiusLabel_ = {};
        if (channel.GetInterfacePtr() != source_ || analyzing != wasAnalyzing_ ||
            acquiring != wasAcquiring_ || recording != recording_) {
            scale_.reset();
            source_ = channel.GetInterfacePtr();
            wasAnalyzing_ = analyzing;
            wasAcquiring_ = acquiring;
            recording_.swap(recording);
        }
        if (value)
            scale_.observe(value->magnitude);
        maximum = scale_.maximum();
        arrowThickness = settings_.thickness;
        if (settings_.overrideColor)
            arrowColor = static_cast<dcom::Color>(settings_.arrowColor);
    }

    const auto &rect = params.rect;
    if (rect.width <= 0 || rect.height <= 0)
        return;
    auto &canvas = params.canvas;
    const auto &palette = params.colorPalette;
    auto &font = canvas.getFont();
    auto &pen = canvas.getPen();
    auto &brush = canvas.getBrush();
    font.setColor(palette.fontColor);
    pen.setWidth(1);
    pen.setStyle(cpsSolid);
    brush.setStyle(cbsClear);
    const auto pixels = [dpi](int logical) { return MulDiv(logical, static_cast<int>(dpi), 96); };
    const int lineHeight = (std::max)(1, canvas.getTextHeight(L"0"));
    const int cx = rect.x + rect.width / 2;
    const int cy = rect.y + rect.height / 2;
    const int half = (std::min)(rect.width, rect.height) / 2;
    const int labelMargin = canvas.getTextWidth(L"330\u00b0") / 2 + pixels(5);
    const bool labels = half >= (std::max)(pixels(60), 4 * lineHeight);
    const int margin = (std::max)(2 * labelMargin, 2 * lineHeight) + pixels(8);
    const int radius = half - (labels ? margin : pixels(2));
    const auto textAt = [&](int x, int y, const std::wstring &text) {
        const int width = canvas.getTextWidth(text);
        RECT bounds{x - width / 2, y - lineHeight / 2, x - width / 2 + width,
                    y - lineHeight / 2 + lineHeight};
        if (bounds.left >= rect.x && bounds.top >= rect.y && bounds.right <= rect.x + rect.width &&
            bounds.bottom <= rect.y + rect.height) {
            canvas.textOut(bounds.left, bounds.top, text);
            return bounds;
        }
        return RECT{};
    };
    const auto end = value ? pv::endpoint(*value, maximum) : std::nullopt;
    if (radius > 1) {
        pen.setColor(palette.ticksColor);
        canvas.circleRadius(cx, cy, radius);
        if (labels) {
            pen.setColor(palette.subticksColor);
            for (int ring = 1; ring < 4; ++ring)
                canvas.circleRadius(cx, cy, radius * ring / 4);
        }
        const auto point = [cx, cy](double x, double y) {
            return Point{cx + static_cast<int>(std::lround(x)), cy + static_cast<int>(std::lround(y))};
        };
        const int angleStep = half >= pixels(85) ? 10 : (labels ? 30 : 90);
        for (int degrees = 0; degrees < 360; degrees += angleStep) {
            const bool major = degrees % 30 == 0;
            const double angle = degrees * std::acos(-1.0) / 180;
            const double x = std::cos(angle);
            const double y = -std::sin(angle);
            const int tick = pixels(major ? 5 : 2);
            auto inner = point((radius - tick) * x, (radius - tick) * y);
            auto outer = point(radius * x, radius * y);
            pen.setColor(major ? palette.ticksColor : palette.subticksColor);
            canvas.moveTo(inner);
            canvas.lineTo(outer);
            if (labels && major) {
                const auto label = point((radius + labelMargin) * x, (radius + lineHeight) * y);
                textAt(label.X, label.Y, std::to_wstring(degrees) + L"\u00b0");
            }
        }
        if (labels) {
            for (int ring = 1; ring <= 4; ++ring) {
                const auto text = number(maximum * (ring / 4.0));
                const auto label = ring == 4 && !unit.empty() ? text + L" " + unit : text;
                const int width = canvas.getTextWidth(label);
                const int y = cy - radius * ring / 4 + lineHeight / 2;
                const auto bounds = textAt(cx + width / 2 + pixels(4), y, label);
                if (ring == 4) {
                    const std::lock_guard lock(stateMutex_);
                    radiusLabel_ = bounds;
                }
            }
        }

        if (end) {
            brush.setColor(arrowColor);
            brush.setStyle(cbsSolid);
            pen.setColor(arrowColor);
            pen.setStyle(cpsClear);
            const int thickness = (std::max)(1, pixels(arrowThickness));
            const auto arrow = pv::arrow_geometry(*end, radius, thickness);
            if (arrow) {
                std::vector<Point> shaft;
                std::vector<Point> head;
                for (const auto &p : arrow->shaft)
                    shaft.push_back(point(p.x, p.y));
                for (const auto &p : arrow->head)
                    head.push_back(point(p.x, p.y));
                canvas.polygon(shaft);
                canvas.polygon(head);
            } else {
                canvas.circleRadius(cx, cy, (std::min)(radius, (std::max)(1, thickness / 2)));
            }
            brush.setStyle(cbsClear);
            pen.setStyle(cpsSolid);
        }
    }
    if (!value) {
        textAt(cx, cy, L"No data");
    } else if (end && end->overrange) {
        const auto label = L"Overrange " + number(value->magnitude) + (unit.empty() ? L"" : L" " + unit);
        const int y = rect.y + rect.height - lineHeight;
        if (textAt(cx, y, label).right == 0)
            textAt(cx, y, L"Overrange");
    }
}
