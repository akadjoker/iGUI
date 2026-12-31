// G3: the public properties of every widget class that no other test reached: each setter with a plain value, each getter, each
// command without arguments, in a widget that has content (tests/G3Specs.hpp), then frames over the result. Generated from the list of
// functions the coverage run found uncovered; the ones with callbacks, events or pointers are in test_g3_api.cpp and the other tests.
// No standard library: ct and C only.

#include "G3Specs.hpp"
#include "ScratchDir.hpp"

#include <stdlib.h>

using namespace rh;
using namespace g3;

namespace
{

void propsBreadcrumbs(Widget* w)
{
    Breadcrumbs* o = static_cast<Breadcrumbs*>(w);
    o->setSeparator(String("x"));
    (void) o->path();
}

void propsOutliner(Widget* w)
{
    Outliner* o = static_cast<Outliner*>(w);
    o->setDragEnabled(true);
    (void) o->dragEnabled();
    (void) o->clear();
    (void) o->selectedNode();
}

void propsRichText(Widget* w)
{
    RichText* o = static_cast<RichText*>(w);
    o->setSelectable(true);
    (void) o->clipOneLine();
    (void) o->clipReplaceSelection(String("x"));
    (void) o->markdown();
    (void) o->scrollable();
}

void propsSearchBar(Widget* w)
{
    SearchBar* o = static_cast<SearchBar*>(w);
    (void) o->placeholder();
}

void propsSplitButton(Widget* w)
{
    SplitButton* o = static_cast<SplitButton*>(w);
    o->setText(String("x"));
    (void) o->text();
}

void propsViewport3D(Widget* w)
{
    Viewport3D* o = static_cast<Viewport3D*>(w);
    o->setFlipY(true);
    o->setOrbitSpeed(0.5f);
    o->setPanSpeed(0.5f);
    o->setZoomSpeed(0.5f);
    o->setOrbit(0.5f, 0.5f);
    (void) o->flipY();
    (void) o->pitch();
    (void) o->texture();
    (void) o->yaw();
    (void) o->sizeHint();
}

void propsAssetBrowser(Widget* w)
{
    AssetBrowser* o = static_cast<AssetBrowser*>(w);
    (void) o->itemCount();
    (void) o->path();
    (void) o->thumbSize();
    (void) o->viewMode();
    (void) o->clearItems();
}

void propsADSRWidget(Widget* w)
{
    ADSRWidget* o = static_cast<ADSRWidget*>(w);
    o->setAttack(0.5f);
    o->setBgColor(Color(10, 20, 30, 255));
    o->setDecay(0.5f);
    o->setFillColor(Color(10, 20, 30, 255));
    o->setHandleColor(Color(10, 20, 30, 255));
    o->setLineColor(Color(10, 20, 30, 255));
    o->setRelease(0.5f);
    o->setShowLabels(true);
    o->setSustain(0.5f);
    (void) o->attack();
    (void) o->decay();
    (void) o->release();
    (void) o->sustain();
}

void propsFader(Widget* w)
{
    Fader* o = static_cast<Fader*>(w);
    o->setCapColor(Color(10, 20, 30, 255));
    o->setTrackColor(Color(10, 20, 30, 255));
    o->setValueText(String("x"));
    (void) o->clearFillColor();
    (void) o->label();
    (void) o->maximum();
    (void) o->minimum();
    (void) o->orientation();
    (void) o->valueText();
}

void propsKnob(Widget* w)
{
    Knob* o = static_cast<Knob*>(w);
    o->setBgColor(Color(10, 20, 30, 255));
    o->setBodyColors(Color(10, 20, 30, 255), Color(10, 20, 30, 255));
    o->setIndicatorColor(Color(10, 20, 30, 255));
    o->setRimColor(Color(10, 20, 30, 255));
    o->setTrackColor(Color(10, 20, 30, 255));
    (void) o->clearArcColor();
    (void) o->label();
    (void) o->maximum();
    (void) o->minimum();
    (void) o->value();
    (void) o->valueText();
}

void propsLinearKnob(Widget* w)
{
    LinearKnob* o = static_cast<LinearKnob*>(w);
    o->setDefault(0.5f);
    o->setFillColor(Color(10, 20, 30, 255));
    o->setLabel(String("x"));
    o->setOrientation(true);
    o->setRange(0.5f, 0.5f);
    o->setShowValue(true);
    o->setThumbColor(Color(10, 20, 30, 255));
    o->setTrackColor(Color(10, 20, 30, 255));
    (void) o->value();
    (void) o->sizeHint();
}

void propsPianoRoll(Widget* w)
{
    PianoRoll* o = static_cast<PianoRoll*>(w);
    o->setNoteColor(Color(10, 20, 30, 255));
    o->setShowOctaveLabels(true);
    (void) o->pitchHi();
    (void) o->pitchLo();
    (void) o->playhead();
}

void propsSpectrumAnalyzer(Widget* w)
{
    SpectrumAnalyzer* o = static_cast<SpectrumAnalyzer*>(w);
    o->setBarColor(Color(10, 20, 30, 255), Color(10, 20, 30, 255));
    o->setBarSpacing(1);
    o->setBgColor(Color(10, 20, 30, 255));
    o->setPeakDecay(0.5f);
    o->setPeakHold(true);
    o->setShowLabels(true);
    (void) o->binCount();
    (void) o->update(0.5f);
}

void propsVUMeter(Widget* w)
{
    VUMeter* o = static_cast<VUMeter*>(w);
    o->setBarSpacing(1);
    o->setPeakHold(true);
    o->setShowScale(true);
    (void) o->channelCount();
    (void) o->orientation();
    (void) o->level(1);
    (void) o->update(0.5f);
}

void propsWaveformView(Widget* w)
{
    WaveformView* o = static_cast<WaveformView*>(w);
    o->setBgColor(Color(10, 20, 30, 255));
    o->setPlayheadColor(Color(10, 20, 30, 255));
    o->setShowCentreLine(true);
    o->setWaveColor(Color(10, 20, 30, 255));
    (void) o->channels();
    (void) o->clearLoop();
    (void) o->resetView();
    (void) o->sampleCount();
    (void) o->sampleRate();
    (void) o->viewEnd();
    (void) o->clearSamples();
}

void propsBatteryGauge(Widget* w)
{
    BatteryGauge* o = static_cast<BatteryGauge*>(w);
    (void) o->isCharging();
    (void) o->percent();
}

void propsDigitalSpeed(Widget* w)
{
    DigitalSpeed* o = static_cast<DigitalSpeed*>(w);
    o->setScale(0.5f);
    o->setUnit(String("x"));
    o->setUnitColor(Color(10, 20, 30, 255));
    o->setValueColor(Color(10, 20, 30, 255));
    (void) o->value();
}

void propsDriveMode(Widget* w)
{
    DriveMode* o = static_cast<DriveMode*>(w);
    (void) o->mode();
    (void) o->modeName();
}

void propsInfoTile(Widget* w)
{
    InfoTile* o = static_cast<InfoTile*>(w);
    o->setIcon(String("x"));
    o->setIconColor(Color(10, 20, 30, 255));
    o->setSuffix(String("x"));
    o->setValue(String("x"));
    o->setValueColor(Color(10, 20, 30, 255));
    (void) o->sizeHint();
}

void propsPowerBar(Widget* w)
{
    PowerBar* o = static_cast<PowerBar*>(w);
    o->setBarBgColor(Color(10, 20, 30, 255));
    o->setNegativeColor(Color(10, 20, 30, 255));
    o->setPositiveColor(Color(10, 20, 30, 255));
    o->setShowTicks(true);
    o->setTickCount(1);
    o->setUnit(String("x"));
    (void) o->maxValue();
    (void) o->minValue();
    (void) o->value();
}

void propsRadialGauge(Widget* w)
{
    RadialGauge* o = static_cast<RadialGauge*>(w);
    o->setArcBgColor(Color(10, 20, 30, 255));
    o->setArcWidth(0.5f);
    o->setFilledArc(true);
    o->setGlowColor(Color(10, 20, 30, 255));
    o->setNeedleColor(Color(10, 20, 30, 255));
    o->setNeedleWidth(0.5f);
    o->setShowGlow(true);
    o->setShowTicks(true);
    o->setStartAngle(0.5f);
    o->setSweepAngle(0.5f);
    o->setTickInterval(0.5f);
    o->setValueColor(Color(10, 20, 30, 255));
    o->setValueDecimals(1);
    o->setRange(0.5f, 0.5f);
    (void) o->maxValue();
    (void) o->minValue();
    (void) o->value();
}

void propsButton(Widget* w)
{
    Button* o = static_cast<Button*>(w);
    o->setAlign(static_cast<TextAlign>(1));
    (void) o->bgColor();
}

void propsIconButton(Widget* w)
{
    IconButton* o = static_cast<IconButton*>(w);
    o->setAnimated(true);
    o->setIconColor(Color(10, 20, 30, 255));
    o->setLineWidth(0.5f);
    (void) o->icon();
    (void) o->isAnimated();
    (void) o->lineWidth();
    (void) o->sizeHint();
}

void propsImageButton(Widget* w)
{
    ImageButton* o = static_cast<ImageButton*>(w);
    o->setBgColor(Color(10, 20, 30, 255));
    o->setIconPadding(0.5f);
    o->setTint(Color(10, 20, 30, 255));
    (void) o->bgColor();
    (void) o->iconPadding();
    (void) o->srcRect();
    (void) o->texture();
    (void) o->tint();
    (void) o->sizeHint();
}

void propsLabel(Widget* w)
{
    Label* o = static_cast<Label*>(w);
    (void) o->elide();
}

void propsLine(Widget* w)
{
    Line* o = static_cast<Line*>(w);
    o->setColor(Color(10, 20, 30, 255));
    o->setThickness(0.5f);
}

void propsLinkLabel(Widget* w)
{
    LinkLabel* o = static_cast<LinkLabel*>(w);
    (void) o->text();
}

void propsRadioButton(Widget* w)
{
    RadioButton* o = static_cast<RadioButton*>(w);
    (void) o->group();
}

void propsSwitch(Widget* w)
{
    Switch* o = static_cast<Switch*>(w);
    o->setOffColor(Color(10, 20, 30, 255));
}

void propsToolbar(Widget* w)
{
    Toolbar* o = static_cast<Toolbar*>(w);
    o->setBgColor(Color(10, 20, 30, 255));
    o->setHeight(0.5f);
    o->setSpacing(0.5f);
    (void) o->height();
    (void) o->spacing();
    (void) o->addSeparator();
    (void) o->sizeHint();
}

void propsChart(Widget* w)
{
    Chart* o = static_cast<Chart*>(w);
    o->setBackgroundColor(Color(10, 20, 30, 255));
    o->setDrawBackground(true);
    o->setLineWidth(0.5f);
    o->setMarkerSize(0.5f);
    o->setSeriesColor(1, Color(10, 20, 30, 255));
    o->setSeriesName(1, String("x"));
    o->setSeriesStyle(1, true, true);
    o->setShowGrid(true);
    (void) o->binEdgesD();
    (void) o->donutRatio();
    (void) o->legendPosition();
    (void) o->lineWidth();
    (void) o->markerSize();
    (void) o->palette();
    (void) o->showGrid();
    (void) o->showLegend();
    (void) o->showPercent();
    (void) o->showValues();
    (void) o->thousandsSeparator();
    (void) o->title();
    (void) o->valueDecimals();
    (void) o->valueSuffix();
    (void) o->xAxisStep();
    (void) o->x(1, 1);
}

void propsCurveEditor(Widget* w)
{
    CurveEditor* o = static_cast<CurveEditor*>(w);
    o->setBgColor(Color(10, 20, 30, 255));
    o->setCurveVisible(1, true);
    o->setDoubleClickEdit(true);
    o->setMonotoneTangents(true);
    o->setShowPlayhead(true);
    o->setKeyLimits(0.5f, 0.5f, 0.5f, 0.5f);
    (void) o->curve(1);
    (void) o->curveCount();
    (void) o->playhead();
    (void) o->viewMaxT();
    (void) o->viewMaxV();
    (void) o->viewMinT();
    (void) o->viewMinV();
    (void) o->clearCurves();
    (void) o->removeCurve(1);
}

void propsGradientEditor(Widget* w)
{
    GradientEditor* o = static_cast<GradientEditor*>(w);
    o->setBarHeight(0.5f);
    o->setShowAlpha(true);
    (void) o->barHeight();
    (void) o->selectedStop();
    (void) o->showAlpha();
    (void) o->stopCount();
    (void) o->stops();
    (void) o->sample(0.5f);
}

void propsHistogramWidget(Widget* w)
{
    HistogramWidget* o = static_cast<HistogramWidget*>(w);
    o->setAutoRange(true);
    o->setBarColor(Color(10, 20, 30, 255));
    o->setShowValues(true);
    o->setBinCount(1);
    (void) o->barColor();
    (void) o->binCount();
    (void) o->mean();
    (void) o->rangeMax();
    (void) o->rangeMin();
    (void) o->stddev();
    (void) o->clearData();
}

void propsPlotWidget(Widget* w)
{
    PlotWidget* o = static_cast<PlotWidget*>(w);
    o->setAutoYRange(true);
    o->setMaxPoints(1);
    o->setSeriesVisible(1, true);
    o->setShowGrid(true);
    o->setShowLegend(true);
    (void) o->series(1);
    (void) o->seriesCount();
    (void) o->clearPoints(1);
    (void) o->clearSeries();
    (void) o->removeSeries(1);
    (void) o->resetView();
}

void propsCodeEditor(Widget* w)
{
    CodeEditor* o = static_cast<CodeEditor*>(w);
    o->setAutoIndent(true);
    o->setExecutionLine(1);
    o->setHighlightOccurrences(true);
    o->setMinimapWidth(0.5f);
    o->setAutocompleteEnabled(true);
    (void) o->autoIndent();
    (void) o->autocompleteEnabled();
    (void) o->breakpoints();
    (void) o->clearBreakpoints();
    (void) o->executionLine();
    (void) o->highlightCurrentLine();
    (void) o->highlightOccurrences();
    (void) o->hoverDelay();
    (void) o->indentUnit();
    (void) o->isSearchBarVisible();
    (void) o->minimapWidth();
    (void) o->showBracketMatch();
    (void) o->showBreakpoints();
    (void) o->showFolding();
    (void) o->showIndentGuides();
    (void) o->showMinimap();
    (void) o->showScopeLines();
    (void) o->showWhitespace();
    (void) o->zoomIn();
    (void) o->zoomOut();
    (void) o->zoomReset();
    (void) o->allCursorsHaveSelection();
    (void) o->anyCursorHasSelection();
    (void) o->clearUndoHistory();
    (void) o->hideSearchBar();
    (void) o->indent();
    (void) o->moveDown(1, true);
    (void) o->moveEnd(true);
    (void) o->moveHome(true);
    (void) o->moveLeft(true, true);
    (void) o->moveRight(true, true);
    (void) o->moveTop(true);
    (void) o->moveUp(1, true);
    (void) o->selectAllOccurrences();
    (void) o->showReplaceBar();
    (void) o->showSearchBar();
    (void) o->toggleComment();
    (void) o->toggleFoldAt(1);
    (void) o->unfoldAll();
    (void) o->shortcuts();
}

void propsComboBox(Widget* w)
{
    ComboBox* o = static_cast<ComboBox*>(w);
    o->setMaxVisible(1);
    (void) o->maxVisible();
    (void) o->currentText();
    (void) o->itemText(1);
}

void propsConsoleWidget(Widget* w)
{
    ConsoleWidget* o = static_cast<ConsoleWidget*>(w);
    o->setAutoScroll(true);
    o->setShowTimestamp(true);
    (void) o->autoScroll();
    (void) o->collapseDuplicates();
    (void) o->maxLines();
    (void) o->showTimestamp();
    (void) o->useThemeColors();
    (void) o->clear();
}

void propsDataGrid(Widget* w)
{
    DataGrid* o = static_cast<DataGrid*>(w);
    o->setReadOnly(true);
    o->setZebraStripes(true);
    (void) o->checkedRows();
    (void) o->clearRows();
    (void) o->isRowChecked(1);
}

void propsTreeGrid(Widget* w)
{
    TreeGrid* o = static_cast<TreeGrid*>(w);
    o->setZebraStripes(true);
    (void) o->selectedNodes();
    (void) o->clearSelection();
    (void) o->nodeCount();
}

void propsDockPanel(Widget* w)
{
    DockPanel* o = static_cast<DockPanel*>(w);
    o->setCloseHides(true);
    (void) o->handleSize();
    (void) o->menuX();
    (void) o->menuY();
}

void propsFileDialog(Widget* w)
{
    FileDialog* o = static_cast<FileDialog*>(w);
    o->setMultiSelect(true);
    o->setShowHidden(true);
    (void) o->appendExtension();
    (void) o->filter();
    (void) o->mode();
    (void) o->multiSelect();
    (void) o->rememberFolderId();
    (void) o->selectedPath();
    (void) o->showHidden();
    (void) o->viewMode();
    (void) o->addBookmark(String("x"), String("x"));
    (void) o->extraRow();
    (void) o->selectedPaths();
}

void propsGizmo2D(Widget* w)
{
    Gizmo2D* o = static_cast<Gizmo2D*>(w);
    o->setAxisLength(0.5f);
    o->setHandleSize(0.5f);
    o->setRotation(0.5f);
    o->setScale(0.5f, 0.5f);
    (void) o->activeAxis();
    (void) o->isDragging();
    (void) o->mode();
    (void) o->positionX();
    (void) o->positionY();
    (void) o->rotation();
    (void) o->scaleX();
    (void) o->scaleY();
}

void propsGizmo3D(Widget* w)
{
    Gizmo3D* o = static_cast<Gizmo3D*>(w);
    (void) o->mode();
    (void) o->modelVisible();
    (void) o->screenScale();
}

void propsProgressBar(Widget* w)
{
    ProgressBar* o = static_cast<ProgressBar*>(w);
    o->setBarColor(Color(10, 20, 30, 255));
    o->setOrientation(static_cast<LayoutDir>(1));
    o->setTextAlign(static_cast<TextAlign>(1));
    o->setTextColor(Color(10, 20, 30, 255));
}

void propsSlider(Widget* w)
{
    Slider* o = static_cast<Slider*>(w);
    o->setValueDecimals(1);
}

void propsSpinBox(Widget* w)
{
    SpinBox* o = static_cast<SpinBox*>(w);
    o->setDecimals(1);
    (void) o->decimals();
    (void) o->dragSensitivity();
    (void) o->maxValue();
    (void) o->minValue();
    (void) o->prefix();
    (void) o->step();
    (void) o->suffix();
}

void propsTimePicker(Widget* w)
{
    TimePicker* o = static_cast<TimePicker*>(w);
    o->setShowSeconds(true);
    (void) o->showSeconds();
    (void) o->sizeHint();
}

void propsAnchorLayout(Widget* w)
{
    AnchorLayout* o = static_cast<AnchorLayout*>(w);
    o->setPadding(0.5f);
    o->setPadding(0.5f, 0.5f);
    (void) o->sizeHint();
}

void propsBorderLayout(Widget* w)
{
    BorderLayout* o = static_cast<BorderLayout*>(w);
    o->setPadding(0.5f);
    o->setPadding(0.5f, 0.5f);
    o->setPadding(0.5f, 0.5f, 0.5f, 0.5f);
    o->setPadding(Edges(2.0f));
    (void) o->sizeHint();
}

void propsCarousel(Widget* w)
{
    Carousel* o = static_cast<Carousel*>(w);
    o->setAutoPlay(true);
    o->setEaseType(static_cast<EaseType>(1));
    o->setLoop(true);
    o->setShowArrows(true);
    o->setShowDots(true);
    (void) o->animDuration();
    (void) o->autoPlay();
    (void) o->autoPlayInterval();
    (void) o->currentPage();
    (void) o->easeType();
    (void) o->loop();
    (void) o->pageCount();
    (void) o->showArrows();
    (void) o->showDots();
    (void) o->prev();
}

void propsCollapsible(Widget* w)
{
    Collapsible* o = static_cast<Collapsible*>(w);
    o->setHeaderColor(Color(10, 20, 30, 255));
    (void) o->isCheckable();
    (void) o->isChecked();
}

void propsFlowLayout(Widget* w)
{
    FlowLayout* o = static_cast<FlowLayout*>(w);
    o->setPadding(0.5f);
    o->setPadding(0.5f, 0.5f);
    o->setPadding(0.5f, 0.5f, 0.5f, 0.5f);
    o->setPadding(Edges(2.0f));
    o->setSpacing(0.5f);
}

void propsFormLayout(Widget* w)
{
    FormLayout* o = static_cast<FormLayout*>(w);
    o->setPadding(0.5f, 0.5f);
    o->setPadding(0.5f, 0.5f, 0.5f, 0.5f);
    o->setPadding(Edges(2.0f));
    o->setSpacing(0.5f);
}

void propsGridLayout(Widget* w)
{
    GridLayout* o = static_cast<GridLayout*>(w);
    o->setCols(1);
    o->setPadding(0.5f);
    o->setPadding(0.5f, 0.5f);
    o->setSpacing(0.5f);
}

void propsSlidePanel(Widget* w)
{
    SlidePanel* o = static_cast<SlidePanel*>(w);
    o->setAnimDuration(0.5f);
    o->setEaseType(static_cast<EaseType>(1));
    o->setShowScrim(true);
    (void) o->animDuration();
    (void) o->easeType();
    (void) o->isOpen();
    (void) o->panelWidth();
    (void) o->showScrim();
    (void) o->side();
    (void) o->sizeHint();
    (void) o->toggle();
}

void propsStackLayout(Widget* w)
{
    StackLayout* o = static_cast<StackLayout*>(w);
    o->setAnimated(true);
    o->setEaseType(static_cast<EaseType>(1));
}

void propsTabLayout(Widget* w)
{
    TabLayout* o = static_cast<TabLayout*>(w);
    o->setTabLabel(1, String("x"));
    (void) o->tabCount();
    (void) o->tabLabel(1);
}

void propsMenu(Widget* w)
{
    Menu* o = static_cast<Menu*>(w);
    (void) o->highlight(1);
}

void propsNodeEditor(Widget* w)
{
    NodeEditor* o = static_cast<NodeEditor*>(w);
    o->setBgColor(Color(10, 20, 30, 255));
    (void) o->node(1);
    (void) o->panY();
    (void) o->clearAll();
    (void) o->clearSelection();
    (void) o->removeNode(1);
    (void) o->selectNode(1);
}

void propsSpinSlider(Widget* w)
{
    SpinSlider* o = static_cast<SpinSlider*>(w);
    (void) o->controlState();
    (void) o->deferredDragMode();
    (void) o->editingInteger();
    (void) o->flat();
    (void) o->label();
    (void) o->readOnly();
    (void) o->suffix();
}

void propsStateMachineEditor(Widget* w)
{
    StateMachineEditor* o = static_cast<StateMachineEditor*>(w);
    (void) o->panX();
    (void) o->panY();
    (void) o->playback();
    (void) o->state(1);
    (void) o->tool();
    (void) o->transition(1);
    (void) o->transitionCount();
    (void) o->zoom();
    (void) o->clearAll();
    (void) o->clearPlayback();
    (void) o->clearSelection();
    (void) o->findState(String("x"));
    (void) o->fitView();
    (void) o->nameRect(1);
    (void) o->openRect(1);
    (void) o->playRect(1);
    (void) o->reset();
    (void) o->selectState(1, true);
    (void) o->selectTransition(1);
    (void) o->stateRect(1);
}

void propsSymbolOutline(Widget* w)
{
    SymbolOutline* o = static_cast<SymbolOutline*>(w);
    o->setFollowsCursor(true);
    (void) o->followsCursor();
}

void propsPropertyGrid(Widget* w)
{
    PropertyGrid* o = static_cast<PropertyGrid*>(w);
    o->setAllowOutOfRange(1, true, true);
    o->setBool(1, true);
    o->setColor(1, Color(10, 20, 30, 255));
    o->setCombo(1, 1);
    o->setDragStep(1, 0.5f);
    o->setFloat(1, 0.5f);
    o->setInt(1, 1);
    o->setRange(1, 0.5f, 0.5f);
    o->setString(1, String("x"));
    o->setSuffix(1, String("x"));
    o->setVec2(1, 0.5f, 0.5f);
    o->setVec3(1, 0.5f, 0.5f, 0.5f);
    o->setVec4(1, 0.5f, 0.5f, 0.5f, 0.5f);
    (void) o->isEditing();
}

void propsTextEdit(Widget* w)
{
    TextEdit* o = static_cast<TextEdit*>(w);
    (void) o->canRedo();
    (void) o->canUndo();
    (void) o->fontScale();
    (void) o->readOnly();
    (void) o->showLineNumbers();
    (void) o->wordWrap();
    (void) o->clearAllMarkers();
    (void) o->clearMarker(1);
    (void) o->copy();
    (void) o->cut();
    (void) o->paste();
    (void) o->selectLine(1);
}

void propsTextInput(Widget* w)
{
    TextInput* o = static_cast<TextInput*>(w);
    (void) o->canRedo();
    (void) o->canUndo();
    (void) o->clearHistory();
    (void) o->mode();
    (void) o->placeholder();
}

void propsThumbnailGrid(Widget* w)
{
    ThumbnailGrid* o = static_cast<ThumbnailGrid*>(w);
    o->setBgColor(Color(10, 20, 30, 255));
    o->setShowLabels(true);
    (void) o->itemCount();
}

void propsTimeline(Widget* w)
{
    Timeline* o = static_cast<Timeline*>(w);
    o->setBgColor(Color(10, 20, 30, 255));
    o->setWheelScrollsTracks(true);
    o->setClipEdgeGrab(0.5f);
    (void) o->allTracks();
    (void) o->clipEdgeGrab();
    (void) o->clipGrab();
    (void) o->edgePadding();
    (void) o->frameRate();
    (void) o->playhead();
    (void) o->selectedTrack();
    (void) o->snapTargets();
    (void) o->snapping();
    (void) o->track(1);
    (void) o->verticalScroll();
    (void) o->wheelScrollsTracks();
}

void propsToolBar(Widget* w)
{
    ToolBar* o = static_cast<ToolBar*>(w);
    o->setItemTooltip(1, String("x"));
    (void) o->cellHeight();
    (void) o->cellWidth();
    (void) o->cellCount();
    (void) o->itemByTooltip(String("x"));
    (void) o->loadImageGrid(String("x"), 1, 1);
}

void propsColorButton(Widget* w)
{
    ColorButton* o = static_cast<ColorButton*>(w);
    o->setShowAlpha(true);
    (void) o->showAlpha();
    (void) o->sizeHint();
}

void propsColorPicker(Widget* w)
{
    ColorPicker* o = static_cast<ColorPicker*>(w);
    (void) o->showAlpha();
    (void) o->sizeHint();
}

void propsTreeView(Widget* w)
{
    TreeView* o = static_cast<TreeView*>(w);
    (void) o->dragEnabled();
    (void) o->multiSelect();
    (void) o->nodeAt(0.5f, 0.5f);
}

void propsCanvas(Widget* w)
{
    Canvas* o = static_cast<Canvas*>(w);
    o->setBgColor(Color(10, 20, 30, 255));
}

void propsFloatWindow(Widget* w)
{
    FloatWindow* o = static_cast<FloatWindow*>(w);
    o->setTitleBarHeight(0.5f);
}

void propsImageView(Widget* w)
{
    ImageView* o = static_cast<ImageView*>(w);
    o->setTint(Color(10, 20, 30, 255));
    (void) o->texture();
}

void propsPageView(Widget* w)
{
    PageView* o = static_cast<PageView*>(w);
    (void) o->pageCount();
    (void) o->page(1);
}

void propsVideoCanvas(Widget* w)
{
    VideoCanvas* o = static_cast<VideoCanvas*>(w);
    o->setBackground(Color(10, 20, 30, 255));
    o->setBox(true, 0.5f, 0.5f, 0.5f, 0.5f);
    o->setOrientation(1, true, false);
    (void) o->quarterTurns();
    (void) o->flipX();
    (void) o->flipY();
    (void) o->boxShown();
    (void) o->fit();
    (void) o->frameHeight();
    (void) o->frameWidth();
    (void) o->refresh();
    (void) o->texture();
    (void) o->viewPanX();
    (void) o->viewPanY();
    (void) o->zoom();
    (void) o->imageToScreen(0.5f, 0.5f);
}

void propsBoxLayout(Widget* w)
{
    BoxLayout* o = static_cast<BoxLayout*>(w);
    o->setPadding(0.5f, 0.5f);
}

void propsInputBox(Widget* w)
{
    InputBox* o = static_cast<InputBox*>(w);
    o->setAcceptLabel(String("x"));
    o->setPlaceholder(String("x"));
}

void propsDatePicker(Widget* w)
{
    DatePicker* o = static_cast<DatePicker*>(w);
    (void) o->sizeHint();
}

void propsOverlay(Widget* w)
{
    Overlay* o = static_cast<Overlay*>(w);
    (void) o->sizeHint();
}

void propsMenuBar(Widget* w)
{
    MenuBar* o = static_cast<MenuBar*>(w);
    (void) o->menuTitle(1);
    (void) o->titleRect(1);
}

void propsPlotChart(Widget* w)
{
    PlotChart* o = static_cast<PlotChart*>(w);
    o->setCursorEnabled(true);
    o->setExtent(0.5, 0.5);
    o->setLegendAutoToggle(true);
    o->setLegendVisible(true);
    o->setTimeAxis(true);
    (void) o->clearBands();
    (void) o->clearExtent();
    (void) o->clearMarkers();
    (void) o->clearRange();
    (void) o->clearReadout();
    (void) o->clearStats();
    (void) o->fitX();
    (void) o->hoverPoint();
    (void) o->hoverSeries();
    (void) o->interactive();
    (void) o->layerByReference();
    (void) o->removeMarker(1);
    (void) o->seriesInfo(1);
    (void) o->seriesPointCount(1);
    (void) o->sizeHint();
    (void) o->yTick(1, 1);
    (void) o->yTickCount(1);
}

void propsListBox(Widget* w)
{
    ListBox* o = static_cast<ListBox*>(w);
    (void) o->clearSelection();
}

void propsListWidget(Widget* w)
{
    ListWidget* o = static_cast<ListWidget*>(w);
    (void) o->clearSelection();
}

void propsSideTabBar(Widget* w)
{
    SideTabBar* o = static_cast<SideTabBar*>(w);
    o->setPageLabel(1, String("x"));
}

struct Entry
{
    const char* name;
    void (*props)(Widget*);
};

const Entry kEntries[] = {
    {"Breadcrumbs", &propsBreadcrumbs},
    {"Outliner", &propsOutliner},
    {"RichText", &propsRichText},
    {"SearchBar", &propsSearchBar},
    {"SplitButton", &propsSplitButton},
    {"Viewport3D", &propsViewport3D},
    {"AssetBrowser", &propsAssetBrowser},
    {"ADSRWidget", &propsADSRWidget},
    {"Fader", &propsFader},
    {"Knob", &propsKnob},
    {"LinearKnob", &propsLinearKnob},
    {"PianoRoll", &propsPianoRoll},
    {"SpectrumAnalyzer", &propsSpectrumAnalyzer},
    {"VUMeter", &propsVUMeter},
    {"WaveformView", &propsWaveformView},
    {"BatteryGauge", &propsBatteryGauge},
    {"DigitalSpeed", &propsDigitalSpeed},
    {"DriveMode", &propsDriveMode},
    {"InfoTile", &propsInfoTile},
    {"PowerBar", &propsPowerBar},
    {"RadialGauge", &propsRadialGauge},
    {"Button", &propsButton},
    {"IconButton", &propsIconButton},
    {"ImageButton", &propsImageButton},
    {"Label", &propsLabel},
    {"Line", &propsLine},
    {"LinkLabel", &propsLinkLabel},
    {"RadioButton", &propsRadioButton},
    {"Switch", &propsSwitch},
    {"Toolbar", &propsToolbar},
    {"Chart", &propsChart},
    {"CurveEditor", &propsCurveEditor},
    {"GradientEditor", &propsGradientEditor},
    {"HistogramWidget", &propsHistogramWidget},
    {"PlotWidget", &propsPlotWidget},
    {"CodeEditor", &propsCodeEditor},
    {"ComboBox", &propsComboBox},
    {"ConsoleWidget", &propsConsoleWidget},
    {"DataGrid", &propsDataGrid},
    {"TreeGrid", &propsTreeGrid},
    {"DockPanel", &propsDockPanel},
    {"FileDialog", &propsFileDialog},
    {"Gizmo2D", &propsGizmo2D},
    {"Gizmo3D", &propsGizmo3D},
    {"ProgressBar", &propsProgressBar},
    {"Slider", &propsSlider},
    {"SpinBox", &propsSpinBox},
    {"TimePicker", &propsTimePicker},
    {"AnchorLayout", &propsAnchorLayout},
    {"BorderLayout", &propsBorderLayout},
    {"Carousel", &propsCarousel},
    {"Collapsible", &propsCollapsible},
    {"FlowLayout", &propsFlowLayout},
    {"FormLayout", &propsFormLayout},
    {"GridLayout", &propsGridLayout},
    {"SlidePanel", &propsSlidePanel},
    {"StackLayout", &propsStackLayout},
    {"TabLayout", &propsTabLayout},
    {"Menu", &propsMenu},
    {"NodeEditor", &propsNodeEditor},
    {"SpinSlider", &propsSpinSlider},
    {"StateMachineEditor", &propsStateMachineEditor},
    {"SymbolOutline", &propsSymbolOutline},
    {"PropertyGrid", &propsPropertyGrid},
    {"TextEdit", &propsTextEdit},
    {"TextInput", &propsTextInput},
    {"ThumbnailGrid", &propsThumbnailGrid},
    {"Timeline", &propsTimeline},
    {"ToolBar", &propsToolBar},
    {"ColorButton", &propsColorButton},
    {"ColorPicker", &propsColorPicker},
    {"TreeView", &propsTreeView},
    {"Canvas", &propsCanvas},
    {"FloatWindow", &propsFloatWindow},
    {"ImageView", &propsImageView},
    {"PageView", &propsPageView},
    {"VideoCanvas", &propsVideoCanvas},
    {"BoxLayout", &propsBoxLayout},
    {"InputBox", &propsInputBox},
    {"DatePicker", &propsDatePicker},
    {"Overlay", &propsOverlay},
    {"MenuBar", &propsMenuBar},
    {"PlotChart", &propsPlotChart},
    {"ListBox", &propsListBox},
    {"ListWidget", &propsListWidget},
    {"SideTabBar", &propsSideTabBar},
};

void runEntry(const Entry& e)
{
    const Spec* spec = nullptr;
    for (int i = 0; i < kSpecCount; ++i)
        if (strcmp(kSpecs[i].name, e.name) == 0) spec = &kSpecs[i];
    if (!spec)
    {
        check(false, (String(e.name) + ": a spec for the class").c_str());
        return;
    }
    printf("%s\n", e.name);
    Harness h(1280.0f, 720.0f);
    WidgetApp& app = h.app;
    Widget* holder = h.root()->createChild<Widget>();
    holder->setRect(Rect(0.0f, 0.0f, 1280.0f, 720.0f));
    Widget* w = spec->make(holder);
    if (spec->kind == InHolder) w->setRect(Rect(40.0f, 40.0f, 320.0f, 220.0f));
    if (spec->fill) spec->fill(w);
    if (spec->kind == AsPopup) app.showPopup(w, holder, true);
    else if (spec->kind == AsDialog) static_cast<Dialog*>(w)->show();
    else if (spec->kind == AsFloat) w->setRect(Rect(100.0f, 100.0f, 360.0f, 260.0f));
    h.relayout();
    h.frames(2);
    const uint32_t deletions = app.deletions();
    e.props(w);
    h.relayout();
    h.frames(3);
    if (spec->kind == InHolder) holder->removeChild(w);
    else if (spec->kind == AsFloat)
    {
        if (app.deletions() == deletions) app.removeFloat(static_cast<FloatWindow*>(w));
    }
    else app.closePopup();
    h.frames(2);
}

} // namespace

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    ScratchDir scratch;
    const char* only = nullptr;
    for (int i = 1; i < argc; ++i)
        if (strncmp(argv[i], "--only=", 7) == 0) only = argv[i] + 7;
    for (const Entry& e: kEntries)
        if (!only || strstr(e.name, only)) runEntry(e);
    shutdown();
    if (failures())
    {
        printf("%d FAILED\n", failures());
        return 1;
    }
    printf("props: %d classes\n", static_cast<int>(sizeof kEntries / sizeof kEntries[0]));
    return 0;
}
