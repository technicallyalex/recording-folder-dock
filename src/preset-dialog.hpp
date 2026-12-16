// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QApplication>
#include <QAbstractItemView>
#include <QCloseEvent>
#include <QDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLayout>
#include <QMessageBox>
#include <QPointer>
#include <QScreen>
#include "preset-inspector.hpp"
#include <QTimer>
#include <functional>

class PresetDialog final : public QDialog {
public:
	using QDialog::QDialog;
	std::function<bool()> hasUnsavedChanges;
	// Dependency injection for deterministic headless tests and widget captures.
	inline static std::function<QRect(const QWidget *)> screenArea = [](const QWidget *widget) {
		auto *screen = widget->screen();
		return screen ? screen->availableGeometry() : QRect(0, 0, 1024, 768);
	};
	void done(int result) override
	{
		closing_ = true;
		QDialog::done(result);
	}
	void reject() override
	{
		if (!hasUnsavedChanges || !hasUnsavedChanges()) {
			done(QDialog::Rejected);
			return;
		}
		if (prompt_) {
			prompt_->raise();
			return;
		}
		auto *prompt = new QMessageBox(
			QMessageBox::Question, QCoreApplication::translate("FolderDock", "Unsaved changes"),
			QCoreApplication::translate("FolderDock", "Discard unsaved settings changes and close?"),
			QMessageBox::Discard | QMessageBox::Cancel, this);
		prompt_ = prompt;
		prompt->setObjectName("presetClosePrompt");
		prompt->setDefaultButton(QMessageBox::Cancel);
		prompt->setAttribute(Qt::WA_DeleteOnClose);
		connect(prompt, &QMessageBox::finished, this, [this](int result) {
			prompt_.clear();
			if (result == QMessageBox::Discard)
				done(QDialog::Rejected);
		});
		prompt->open();
	}

protected:
	void keyPressEvent(QKeyEvent *event) override
	{
		// Typing a filename must not activate an unrelated default dialog button.
		if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
		    (qobject_cast<QLineEdit *>(focusWidget()) || qobject_cast<QAbstractItemView *>(focusWidget()))) {
			event->accept();
			return;
		}
		QDialog::keyPressEvent(event);
	}
	void closeEvent(QCloseEvent *event) override
	{
		if (closing_) {
			event->accept();
			return;
		}
		event->ignore();
		reject();
	}

private:
	QPointer<QMessageBox> prompt_;
	bool closing_ = false;
};

class PresetWindowSizer final : public QObject {
public:
	PresetWindowSizer(PresetDialog *dialog, PresetInspector *inspector)
		: QObject(dialog),
		  dialog_(dialog),
		  inspector_(inspector)
	{
		dialog->installEventFilter(this);
		dialog->layout()->setSizeConstraint(QLayout::SetNoConstraint);
	}
	void requestFit(bool disclosure = false)
	{
		if (disclosure) {
			disclosureHeight_ = dialog_->height();
			disclosureNeeded_ = lastNeeded_;
			disclosurePasses_ = 3;
		}
		if (queued_)
			return;
		queued_ = true;
		QTimer::singleShot(0, this, [this] {
			queued_ = false;
			fit();
		});
	}
	void fit()
	{
		const QRect work = PresetDialog::screenArea(dialog_);
		const QSize frame = dialog_->frameGeometry().size() - dialog_->size();
		const QSize available(qMax(1, work.width() - qMax(0, frame.width())),
				      qMax(1, work.height() - qMax(0, frame.height())));
		inspector_->setMinimumHeight(qBound(90, available.height() / 3, 210));
		dialog_->ensurePolished();
		const auto margins = dialog_->layout()->contentsMargins();
		const int minimumWidth =
			qMax(760, qMax(dialog_->layout()->minimumSize().width(),
				       inspector_->contentMinimumWidth() + margins.left() + margins.right()));
		const int width = qMin(available.width(), qMax(minimumWidth, dialog_->width()));
		dialog_->layout()->activate();
		const int innerWidth = width - margins.left() - margins.right();
		int needed = margins.top() + margins.bottom();
		int visible = 0;
		for (int i = 0; i < dialog_->layout()->count(); ++i) {
			auto *item = dialog_->layout()->itemAt(i);
			if (item->isEmpty())
				continue;
			if (visible++)
				needed += dialog_->layout()->spacing();
			needed += item->widget() == inspector_
					  ? inspector_->contentMinimumHeight(innerWidth)
					  : qMax(item->minimumSize().height(),
						 item->hasHeightForWidth() ? item->heightForWidth(innerWidth) : 0);
		}
		// Keep the pre-toggle geometry while nested Qt layouts settle over queued requests.
		const int targetHeight = disclosurePasses_ > 0 && disclosureNeeded_ > 0
						 ? disclosureHeight_ + needed - disclosureNeeded_
						 : dialog_->height();
		lastNeeded_ = needed;
		dialog_->setMinimumSize(qMin(minimumWidth, available.width()),
					qMin(qMax(480, needed), available.height()));
		dialog_->setMaximumSize(available);
		dialog_->resize(QSize(width, targetHeight).boundedTo(available).expandedTo(dialog_->minimumSize()));
		const auto rect = dialog_->frameGeometry();
		dialog_->move(qBound(work.left(), rect.left(), qMax(work.left(), work.right() - rect.width() + 1)),
			      qBound(work.top(), rect.top(), qMax(work.top(), work.bottom() - rect.height() + 1)));
		if (disclosurePasses_ > 0 && --disclosurePasses_ > 0)
			requestFit();
	}

protected:
	bool eventFilter(QObject *, QEvent *event) override
	{
		if (event->type() == QEvent::Show || event->type() == QEvent::Resize ||
		    event->type() == QEvent::FontChange || event->type() == QEvent::LayoutRequest ||
		    event->type() == QEvent::ScreenChangeInternal)
			requestFit();
		return false;
	}

private:
	PresetDialog *dialog_;
	PresetInspector *inspector_;
	bool queued_ = false;
	int disclosurePasses_ = 0;
	int disclosureHeight_ = 0, disclosureNeeded_ = 0;
	int lastNeeded_ = 0;
};
