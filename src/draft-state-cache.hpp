// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <functional>
#include <optional>
#include <utility>

// GUI-thread draft comparisons are expensive; only edits or a new saved baseline invalidate them.
class DraftStateCache final {
public:
	explicit DraftStateCache(std::function<bool()> evaluate) : evaluate_(std::move(evaluate)) {}
	bool dirty()
	{
		if (!cached_.has_value())
			cached_ = evaluate_();
		return *cached_;
	}
	void invalidate() { cached_.reset(); }

private:
	std::function<bool()> evaluate_;
	std::optional<bool> cached_;
};
