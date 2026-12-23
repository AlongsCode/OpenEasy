#pragma once
#include "../units/grid.hpp"
#include "arguments.hpp"

namespace egrid {

inline Position position(const Arguments &args, Position defaults = {0, 0}) {
    return {args.integer(1, defaults.row), args.integer(2, defaults.col)};
}

inline Range range(Grid &grid, const Arguments &args) {
    const auto first = position(args);
    return {first, {std::min(args.integer(3, first.row), grid.rows() - 1),
                    std::min(args.integer(4, first.col), grid.cols() - 1)}};
}

template<class Func>
bool update_cells(Grid &grid, Range range, Func action) {
    if (!grid.valid(range))
        return false;
    for (int row = range.first.row; row <= range.last.row; ++row)
        for (int col = range.first.col; col <= range.last.col; ++col) {
            Position p{row, col};
            action(p, grid.cell(p));
        }
    grid.redraw();
    return true;
}

inline std::wstring wide(const Arguments &args, int index) {
    return edk::os::to_wide(args.text(index));
}

inline bool valid_col(Grid &grid, int index) {
    return index >= 0 && index < grid.cols();
}

inline bool numeric_col(Grid &grid, int index) {
    if (!valid_col(grid, index))
        return false;
    const auto type = grid.column(index).type;
    return type == CellType::Number || type == CellType::Money;
}

} // namespace egrid
