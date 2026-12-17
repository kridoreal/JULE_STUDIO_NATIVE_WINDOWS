#pragma once

#include <cstdint>
#include <optional>
#include <random>
#include <vector>

namespace jule::labirin {

struct Point
{
    int x = 0;
    int y = 0;

    bool operator==(const Point &) const = default;
};

using MazeGrid = std::vector<std::vector<int>>;

struct Maze
{
    int width = 0;
    int height = 0;
    MazeGrid grid;
    Point start;
    Point exit;
    int shortestPathLength = 0;
};

class MazeGenerator final
{
public:
    MazeGenerator();
    explicit MazeGenerator(std::uint32_t seed);

    Maze generate(int requestedSize = 21);
    static std::optional<std::vector<Point>> solveBfs(
        const MazeGrid &grid,
        Point start,
        Point exit);

private:
    void carveEmergencyPath(MazeGrid &grid, Point start, Point exit) const;

    std::mt19937 random_;
};

} // namespace jule::labirin
