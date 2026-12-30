#pragma once

#include "Theme.hpp"
#include "Widget.hpp"
#include <ct/vector.hpp>
#include <igui/widgets/String.hpp>

// ═════════════════════════════════════════════════════════════════════════════
//  ComboBox - dropdown selector
//    auto* cb = parent->createChild<ComboBox>();
//    cb->addItem("Alpha"); cb->addItem("Beta");
//    cb->selectionChanged.connect([](int idx) { ... });
// ═════════════════════════════════════════════════════════════════════════════

namespace ig
{
namespace retained
{
class ComboBox : public Widget
{
public:
    IG_WIDGET_CLASS(ComboBox, Widget);

    ComboBox();

    /// @brief Add an item to the dropdown list.
    void addItem(const String& text);
    /// @brief Replace all items with the given list.
    void setItems(const ct::Vector<String>& texts)
    {
        clear();
        for (auto& t: texts) addItem(t);
    }
    /// @brief Insert an item at the given index.
    void insertItem(int index, const String& text);
    /// @brief Remove the item at the given index.
    void removeItem(int index);
    /// @brief Remove all items from the combo box.
    void clear();

    /// @brief Get the number of items.
    int itemCount() const
    {
        return static_cast<int>(items_.size());
    }
    /// @brief Get the text of the item at the given index.
    const String& itemText(int index) const;
    /// @brief Set the text of the item at the given index.
    void setItemText(int index, const String& text);

    /// @brief Get the currently selected index.
    int selectedIndex() const
    {
        return selectedIndex_;
    }
    /// @brief Set the selected item by index.
    void setSelectedIndex(int idx);

    /// @brief Get the text of the currently selected item.
    const String& currentText() const;

    /// @brief Window-space rectangle of what is in sight of an item in the open list; false when
    ///        the list is closed or nothing of the item shows.
    bool dropdownItemRect(int index, Rect& out) const;

    /// @brief Set the maximum number of visible dropdown items.
    void setMaxVisible(int n)
    {
        maxVisible_ = n;
    }
    /// @brief Get the maximum number of visible dropdown items.
    int maxVisible() const
    {
        return maxVisible_;
    }

    /// @brief Emitted when the selected item changes.
    Signal<int> selectionChanged;

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;

    /// @brief Open the dropdown popup.
    void openDropdown();
    /// @brief Close the dropdown popup.
    void closeDropdown();
    /// @brief Check if the dropdown is the popup on screen.
    bool isOpen() const;

private:
    float itemWidth(const String& item) const;
    float hintWidth(float widest) const;
    bool widestKnown() const;
    void itemsChanged(bool known, float leaving, float arriving);

    ct::Vector<String> items_;
    int selectedIndex_ = -1;
    int maxVisible_ = 8;
    const Widget* dropdown_ = nullptr; // the list last opened, only compared with the popup
    // the width of the widest item as measured, for sizeHint: worked out once and kept while the items, the font and
    // the text height stay the same (a hint that measured every item would cost that for each layout pass)
    mutable float widestItem_ = -1.0f;
    mutable const ig::retained::Font* widestFont_ = nullptr;
    mutable float widestHeight_ = 0.0f;

    friend class ComboPopup_;
};

} // namespace retained
} // namespace ig
