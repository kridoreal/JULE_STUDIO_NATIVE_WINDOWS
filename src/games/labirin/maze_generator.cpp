#include "maze_generator.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <limits>
#include <stdexcept>

namespace jule::labirin {

MazeGenerator::MazeGenerator()
    : random_(std::random_device{}())
{
}

MazeGenerator::MazeGenerator(std::uint32_t seed)
    : random_(seed)
{
}

Maze MazeGenerator::generate(int requestedSize)
{
    long long normalizedSize = requestedSize == 0 ? 21 : requestedSize;
    if (normalizedSize % 2 == 0) {
        ++normalizedSize;
    }
    normalizedSize = std::clamp(normalizedSize, 15LL, 29LL);

    const int size = static_cast<int>(normalizedSize);
    Maze maze;
    maze.width = size;
    maze.height = size;
    maze.grid.assign(size, std::vector<int>(size, 1));
    maze.start = {1, 1};
    maze.exit = {size - 2, size - 2};
    maze.grid[maze.start.y][maze.start.x] = 0;

    struct Direction
    {
        int dx;
        int dy;
    };
    constexpr std::array<Direction, 4> directions = {{
        {0, -2},
        {0, 2},
        {-2, 0},
        {2, 0}
    }};

    std::vector<Point> stack = {maze.start};
    while (!stack.empty()) {
        const Point current = stack.back();
        auto shuffledDirections = directions;
        std::shuffle(shuffledDirections.begin(), shuffledDirections.end(), random_);

        bool foundNext = false;
        for (const Direction direction : shuffledDirections) {
            const int nextX = current.x + direction.dx;
            const int nextY = current.y + direction.dy;
            if (nextX <= 0 || nextX >= size - 1 ||
                nextY <= 0 || nextY >= size - 1 ||
                maze.grid[nextY][nextX] != 1) {
                continue;
            }

            maze.grid[current.y + direction.dy / 2][current.x + direction.dx / 2] = 0;
            maze.grid[nextY][nextX] = 0;
            stack.push_back({nextX, nextY});
            foundNext = true;
            break;
        }

        if (!foundNext) {
            stack.pop_back();
        }
    }

    maze.grid[maze.exit.y][maze.exit.x] = 0;
    maze.grid[maze.start.y][maze.start.x] = 0;

    std::uniform_int_distribution<int> braidChance(0, 99);
    for (int y = 2; y < size - 2; y += 2) {
        for (int x = 2; x < size - 2; x += 2) {
            if (maze.grid[y][x] != 1 || braidChance(random_) >= 8) {
                continue;
            }

            const bool horizontalOpen = maze.grid[y][x - 1] == 0 && maze.grid[y][x + 1] == 0;
            const bool verticalOpen = maze.grid[y - 1][x] == 0 && maze.grid[y + 1][x] == 0;
            if (horizontalOpen || verticalOpen) {
                maze.grid[y][x] = 0;
            }
        }
    }

    const auto shortestPath = solveBfs(maze.grid, maze.start, maze.exit);
    if (!shortestPath || shortestPath->empty()) {
        carveEmergencyPath(maze.grid, maze.start, maze.exit);
    }

    maze.shortestPathLength = shortestPath
        ? static_cast<int>(shortestPath->size()) - 1
        : std::abs(maze.exit.x - maze.start.x) + std::abs(maze.exit.y - maze.start.y);
    return maze;
}

std::optional<std::vector<Point>> MazeGenerator::solveBfs(
    const MazeGrid &grid,
    Point start,
    Point exit)
{
    if (grid.empty() || grid.front().empty()) {
        throw std::invalid_argument("Maze grid must not be empty.");
    }
    if (grid.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
        grid.front().size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        throw std::length_error("Maze dimensions are too large to solve.");
    }

    const int height = static_cast<int>(grid.size());
    const int width = static_cast<int>(grid.front().size());
    for (const auto &row : grid) {
        if (row.size() != static_cast<std::size_t>(width)) {
            throw std::invalid_argument("Maze grid rows must have equal width.");
        }
    }
    if (start.x < 0 || start.x >= width || start.y < 0 || start.y >= height ||
        exit.x < 0 || exit.x >= width || exit.y < 0 || exit.y >= height) {
        return std::nullopt;
    }
    if (grid[start.y][start.x] != 0 || grid[exit.y][exit.x] != 0) {
        return std::nullopt;
    }

    if (height > std::numeric_limits<int>::max() / width) {
        throw std::length_error("Maze grid is too large to solve.");
    }
    const std::size_t cellCount = static_cast<std::size_t>(width) *
        static_cast<std::size_t>(height);

    const int startIndex = start.y * width + start.x;
    const int exitIndex = exit.y * width + exit.x;
    std::vector<int> parent(cellCount, -1);
    std::vector<int> queue(cellCount);
    std::size_t head = 0;
    std::size_t tail = 0;
    queue[tail++] = startIndex;
    parent[startIndex] = startIndex;

    constexpr std::array<Point, 4> directions = {{
        {0, -1},
        {0, 1},
        {-1, 0},
        {1, 0}
    }};

    while (head < tail) {
        const int currentIndex = queue[head++];
        if (currentIndex == exitIndex) {
            std::vector<Point> path;
            int index = exitIndex;
            while (index != startIndex) {
                path.push_back({index % width, index / width});
                index = parent[index];
            }
            path.push_back(start);
            std::reverse(path.begin(), path.end());
            return path;
        }

        const int currentX = currentIndex % width;
        const int currentY = currentIndex / width;
        for (const Point direction : directions) {
            const int nextX = currentX + direction.x;
            const int nextY = currentY + direction.y;
            if (nextX < 0 || nextX >= width || nextY < 0 || nextY >= height ||
                grid[nextY][nextX] != 0) {
                continue;
            }

            const int nextIndex = nextY * width + nextX;
            if (parent[nextIndex] != -1) {
                continue;
            }
            parent[nextIndex] = currentIndex;
            queue[tail++] = nextIndex;
        }
    }

    return std::nullopt;
}

void MazeGenerator::carveEmergencyPath(MazeGrid &grid, Point start, Point exit) const
{
    int currentX = start.x;
    int currentY = start.y;
    while (currentX != exit.x) {
        grid[currentY][currentX] = 0;
        currentX += currentX < exit.x ? 1 : -1;
    }
    while (currentY != exit.y) {
        grid[currentY][currentX] = 0;
        currentY += currentY < exit.y ? 1 : -1;
    }
    grid[exit.y][exit.x] = 0;
}

} // namespace jule::labirin
