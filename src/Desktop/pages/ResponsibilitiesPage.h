#pragma once

#include "widgets/CommonWidgets.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QListView;
class QPushButton;
class QSortFilterProxyModel;
class QStackedWidget;
class QStandardItemModel;
class QTableView;
class QTreeView;

namespace equilorien::desktop {

class ResponsibilitiesPage : public WorkspacePage {
    Q_OBJECT
public:
    explicit ResponsibilitiesPage(WorkspaceFacade *facade, QWidget *parent = nullptr);

    void refresh() override;

    // Brings one responsibility into view, clearing filters that hide it.
    void selectResponsibility(const QString &id);

private:
    void rebuildFilters();
    void applyFilters();
    void applySort();
    void applyViewMode(int index);
    void updateSelectionActions();
    void updateEmptyLabel();
    void updateCaptureFeedback();
    void openEditor();
    void openBulkEdit();
    void capture();

    QStandardItemModel *m_model = nullptr;
    QSortFilterProxyModel *m_proxy = nullptr;
    QLineEdit *m_search = nullptr;
    QComboBox *m_categoryFilter = nullptr;
    QComboBox *m_statusFilter = nullptr;
    QComboBox *m_viewMode = nullptr;
    QComboBox *m_sortMode = nullptr;
    QStackedWidget *m_views = nullptr;
    QListView *m_listView = nullptr;
    QTableView *m_tableView = nullptr;
    QTreeView *m_treeView = nullptr;
    QPushButton *m_newButton = nullptr;
    QPushButton *m_bulkButton = nullptr;
    QPushButton *m_captureButton = nullptr;
    QLineEdit *m_capture = nullptr;
    QLabel *m_captureFeedback = nullptr;
    QLabel *m_emptyLabel = nullptr;
};

} // namespace equilorien::desktop
