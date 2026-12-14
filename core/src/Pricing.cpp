#include "ctrlboard/core/Pricing.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace ctrlboard::core {

std::optional<Purchase> cheapestPurchase(const Offer& offer, int needed) {
    if (needed <= 0) return std::nullopt;
    std::vector<PriceBreak> breaks;
    for (const PriceBreak& entry : offer.breaks) {
        if (entry.quantity > 0 && entry.unitPrice >= 0 && std::isfinite(entry.unitPrice)) breaks.push_back(entry);
    }
    if (breaks.empty()) return std::nullopt;
    std::sort(breaks.begin(), breaks.end(), [](const PriceBreak& a, const PriceBreak& b) { return a.quantity < b.quantity; });
    const int step = std::max(1, offer.multiple);
    const auto upToStep = [&](long long quantity) { return (quantity + step - 1) / step * step; };
    // The price of a piece when so many are bought: that of the largest break not above it.
    const auto priceAt = [&](long long quantity) -> const PriceBreak* {
        const PriceBreak* found = nullptr;
        for (const PriceBreak& entry : breaks) {
            if (entry.quantity <= quantity) found = &entry;
        }
        return found;
    };
    // What may be bought: what is needed, at least the minimum and the first break, in whole steps; and every
    // break above that, in whole steps.
    const long long least = upToStep(std::max<long long>({needed, offer.minimum, breaks.front().quantity}));
    std::set<long long> tried = {least};
    for (const PriceBreak& entry : breaks) {
        if (entry.quantity > least) tried.insert(upToStep(entry.quantity));
    }
    // The cheapest of what the supplier has in stock; only when none of it is in stock, the cheapest at all.
    const auto cheapest = [&](bool inStockOnly) {
        std::optional<Purchase> best;
        for (const long long quantity : tried) {
            if (inStockOnly && offer.stock >= 0 && quantity > offer.stock) continue;
            const PriceBreak* price = priceAt(quantity);
            if (!price) continue;
            const double total = static_cast<double>(quantity) * price->unitPrice;
            // Of equal totals the fewer pieces (they come first).
            if (best && total >= best->total - 1e-9) continue;
            Purchase purchase;
            purchase.needed = needed;
            purchase.quantity = static_cast<int>(quantity);
            purchase.unitPrice = price->unitPrice;
            purchase.total = total;
            purchase.priceFrom = price->quantity;
            best = purchase;
        }
        return best;
    };
    std::optional<Purchase> best = cheapest(true);
    if (!best) best = cheapest(false);
    if (!best) return std::nullopt;
    best->moreForLess = best->quantity > least;
    best->shortOfStock = offer.stock >= 0 && best->quantity > offer.stock;
    return best;
}

}  // namespace ctrlboard::core
