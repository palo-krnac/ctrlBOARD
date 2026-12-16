#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ctrlboard::core {

// The price of a part from 'quantity' pieces up.
struct PriceBreak {
    int quantity = 1;
    double unitPrice = 0;
};

// What a supplier asks for a part: its prices by quantity (quantity discounts), what it has in stock, the fewest
// pieces it sells and in what steps. Kept with the board, with the day it was found, so that the costing of a
// board can be done again and shown to someone else as it was.
struct Offer {
    std::string mpn;        // the manufacturer's part number the offer is for (a part's field mpn)
    std::string supplier;   // "Mouser", "TME", "LCSC" ...
    std::string sku;        // the supplier's own number (a part's field supplier_pn)
    std::string currency = "EUR";
    std::string url;
    std::string fetched;    // the day the prices were found, "2026-12-14"
    int stock = -1;         // pieces in stock; -1 not known
    int minimum = 1;        // the fewest pieces sold
    int multiple = 1;       // sold in steps of so many pieces
    std::vector<PriceBreak> breaks;   // by quantity, from the smallest
};

// How to buy what a board needs from one offer.
struct Purchase {
    int needed = 0;          // pieces needed
    int quantity = 0;        // pieces bought: more when the minimum, the step or a cheaper break asks for it
    double unitPrice = 0;    // the price of a piece at that quantity
    double total = 0;        // quantity x unit price
    int priceFrom = 0;       // the quantity of the break whose price it is
    bool moreForLess = false;   // more pieces than needed bought because they cost less in all (the next break)
    bool shortOfStock = false;  // the supplier has fewer in stock than are bought
};

// The cheapest way to get 'needed' pieces from an offer. Every break from the needed quantity up is tried,
// as are the minimum and the step: 90 pieces at 0.10 cost 9.00, but if from 100 a piece costs 0.08, 100
// pieces cost 8.00 - then 100 are bought. Of equal totals the fewer pieces. Nothing when the offer has no
// prices or nothing is needed.
std::optional<Purchase> cheapestPurchase(const Offer& offer, int needed);

// A line of the bill of materials with what it costs.
struct CostLine {
    std::vector<std::string> references;
    std::string value, footprint, manufacturer, mpn, supplierPn;
    int perBoard = 0;   // pieces on one board
    int needed = 0;     // pieces for all the boards, with the spares
    std::optional<Offer> offer;         // the offer chosen: the cheapest in all, in stock before short of it
    std::optional<Purchase> purchase;
    double total = 0;                   // in the currency of the costing
    std::string note;                   // why there is no price: no part number, no offer, ...
};

struct CostOptions {
    int boards = 1;
    // Spare pieces the assembler needs (feeders lose some): so many percent more, at least so many pieces
    // more per line. 0 and 0: just what goes on the boards.
    double sparePercent = 0;
    int spareMinimum = 0;
    // The currency of the costing, and what one unit of another costs in it ("USD" -> 0.92). Offers in a
    // currency without a rate are not used.
    std::string currency = "EUR";
    std::map<std::string, double> rates;
};

struct BomCost {
    std::vector<CostLine> lines;   // the parts to buy, in the order of the bill of materials
    int boards = 1;
    std::string currency = "EUR";
    double total = 0;              // all the lines with a price
    double perBoard = 0;           // total / boards
    int priced = 0, unpriced = 0;  // lines with and without a price
    int shortOfStock = 0;          // lines whose chosen supplier has fewer in stock than are bought
};

// What the parts of a board cost is found by io::costBom, which groups the parts as the bill of materials does.

}  // namespace ctrlboard::core
