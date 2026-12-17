#include "games/labirin/maze_generator.h"

#include <QtTest>

#include <array>
#include <cstdlib>
#include <stdexcept>
#include <utility>

class MazeGeneratorTest final : public QObject
{
    Q_OBJECT

private slots:
    void generatedMazesAreOddAndSolvable();
    void solverFindsShortestPathAndDetectsUnreachableExit();
    void seededGenerationIsRepeatable();
    void solverRejectsRaggedGrid();
};

void MazeGeneratorTest::generatedMazesAreOddAndSolvable()
{
    const std::array<std::pair<int, int>, 6> cases = {{
        {14, 15},
        {16, 17},
        {21, 21},
        {30, 29},
        {0, 21},
        {-4, 15}
    }};

    std::uint32_t seed = 41;
    for (const auto &[requestedSize, expectedSize] : cases) {
        jule::labirin::MazeGenerator generator(seed++);
        const jule::labirin::Maze maze = generator.generate(requestedSize);
        QCOMPARE(maze.width, expectedSize);
        QCOMPARE(maze.height, expectedSize);
        QCOMPARE(static_cast<int>(maze.grid.size()), expectedSize);
        QCOMPARE(static_cast<int>(maze.grid.front().size()), expectedSize);

        const auto path = jule::labirin::MazeGenerator::solveBfs(
            maze.grid, maze.start, maze.exit);
        QVERIFY(path.has_value());
        QCOMPARE(static_cast<int>(path->size()) - 1, maze.shortestPathLength);
        QVERIFY(path->front() == maze.start);
        QVERIFY(path->back() == maze.exit);

        for (std::size_t index = 0; index < path->size(); ++index) {
            const auto point = (*path)[index];
            QCOMPARE(maze.grid[point.y][point.x], 0);
            if (index > 0) {
                const auto previous = (*path)[index - 1];
                QCOMPARE(std::abs(point.x - previous.x) + std::abs(point.y - previous.y), 1);
            }
        }
    }
}

void MazeGeneratorTest::solverFindsShortestPathAndDetectsUnreachableExit()
{
    const jule::labirin::MazeGrid grid = {
        {1, 1, 1, 1, 1},
        {1, 0, 0, 0, 1},
        {1, 1, 1, 0, 1},
        {1, 1, 1, 0, 1},
        {1, 1, 1, 1, 1}
    };
    const jule::labirin::Point start{1, 1};
    const jule::labirin::Point exit{3, 3};

    const auto path = jule::labirin::MazeGenerator::solveBfs(grid, start, exit);
    QVERIFY(path.has_value());
    QCOMPARE(static_cast<int>(path->size()) - 1, 4);

    const auto nearbyExit = jule::labirin::MazeGenerator::solveBfs(
        grid, start, {3, 1});
    QVERIFY(nearbyExit.has_value());
    QCOMPARE(static_cast<int>(nearbyExit->size()) - 1, 2);

    QVERIFY(!jule::labirin::MazeGenerator::solveBfs(
        grid, start, {1, 3}).has_value());
}

void MazeGeneratorTest::seededGenerationIsRepeatable()
{
    jule::labirin::MazeGenerator first(2026);
    jule::labirin::MazeGenerator second(2026);
    const jule::labirin::Maze firstMaze = first.generate();
    const jule::labirin::Maze secondMaze = second.generate();
    QVERIFY(firstMaze.grid == secondMaze.grid);
}

void MazeGeneratorTest::solverRejectsRaggedGrid()
{
    const jule::labirin::MazeGrid grid = {
        {1, 1, 1},
        {1, 0},
        {1, 1, 1}
    };
    QVERIFY_EXCEPTION_THROWN(
        jule::labirin::MazeGenerator::solveBfs(grid, {1, 1}, {1, 1}),
        std::invalid_argument);
}

QTEST_GUILESS_MAIN(MazeGeneratorTest)

#include "maze_generator_test.moc"
