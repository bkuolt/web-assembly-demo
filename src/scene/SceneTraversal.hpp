/**
 * @file SceneTraversal.hpp
 * @brief Iterative, cycle-safe scene-graph traversal utilities for `bgl::scene`.
 */
#ifndef BGL_SCENE_SCENETRAVERSAL_HPP
#define BGL_SCENE_SCENETRAVERSAL_HPP

#include "scene/Scene.hpp"
#include <cstdint>
#include <glm/glm.hpp>
#include <memory>
#include <span>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace bgl::scene {

/**
 * @brief Iteratively traverses a subtree rooted at `root` with cycle and depth guards.
 * @tparam Fn Callable accepting `(const SceneNode&, uint32_t depth)` and optionally returning `bool`
 *         (`false` prunes the node's children).
 * @param root Root node of the subtree.
 * @param onNode Visitor invoked in pre-order for each unvisited node.
 * @param maxDepth Maximum traversal depth before pruning.
 */
template <typename Fn>
void TraverseNodeSubtree(const SceneNode& root, Fn&& onNode, uint32_t maxDepth = 256u) {
    struct StackEntry {
        const SceneNode* node{nullptr};
        uint32_t depth{0};
    };
    std::vector<StackEntry> stack;
    stack.reserve(64);
    std::unordered_set<const SceneNode*> visited;
    visited.reserve(64);

    stack.push_back({&root, 0u});
    while (!stack.empty()) {
        const auto [node, depth] = stack.back();
        stack.pop_back();
        if (!node || depth >= maxDepth || !visited.insert(node).second) {
            continue;
        }
        bool descend{true};
        if constexpr (std::is_same_v<std::invoke_result_t<Fn, const SceneNode&, uint32_t>, bool>) {
            descend = onNode(*node, depth);
        } else {
            onNode(*node, depth);
        }
        if (descend) {
            for (auto it = node->children.rbegin(); it != node->children.rend(); ++it) {
                if (*it) {
                    stack.push_back({it->get(), depth + 1u});
                }
            }
        }
    }
}

/**
 * @brief Iteratively traverses all root nodes of a `Scene` with cycle and depth guards.
 * @tparam Fn Callable accepting `(const SceneNode&, uint32_t depth)` and optionally returning `bool`.
 * @param roots Root node span (e.g. `scene.rootNodes`).
 * @param onNode Visitor invoked in pre-order for each unvisited node.
 * @param maxDepth Maximum traversal depth before pruning.
 */
template <typename Fn>
void TraverseSceneNodes(std::span<const std::shared_ptr<SceneNode>> roots, Fn&& onNode, uint32_t maxDepth = 256u) {
    struct StackEntry {
        const SceneNode* node{nullptr};
        uint32_t depth{0};
    };
    std::vector<StackEntry> stack;
    stack.reserve(64);
    std::unordered_set<const SceneNode*> visited;
    visited.reserve(64);

    for (auto it = roots.rbegin(); it != roots.rend(); ++it) {
        if (*it) {
            stack.push_back({it->get(), 0u});
        }
    }
    while (!stack.empty()) {
        const auto [node, depth] = stack.back();
        stack.pop_back();
        if (!node || depth >= maxDepth || !visited.insert(node).second) {
            continue;
        }
        bool descend{true};
        if constexpr (std::is_same_v<std::invoke_result_t<Fn, const SceneNode&, uint32_t>, bool>) {
            descend = onNode(*node, depth);
        } else {
            onNode(*node, depth);
        }
        if (descend) {
            for (auto it = node->children.rbegin(); it != node->children.rend(); ++it) {
                if (*it) {
                    stack.push_back({it->get(), depth + 1u});
                }
            }
        }
    }
}

/**
 * @brief Iteratively traverses mutable root nodes of a `Scene` with cycle and depth guards.
 * @tparam Fn Callable accepting `(SceneNode&, uint32_t depth)` and optionally returning `bool`.
 * @param roots Mutable root node span (e.g. `scene.rootNodes`).
 * @param onNode Visitor invoked in pre-order for each unvisited node.
 * @param maxDepth Maximum traversal depth before pruning.
 */
template <typename Fn>
void TraverseSceneNodesMutable(std::span<const std::shared_ptr<SceneNode>> roots, Fn&& onNode,
                               uint32_t maxDepth = 256u) {
    struct StackEntry {
        SceneNode* node{nullptr};
        uint32_t depth{0};
    };
    std::vector<StackEntry> stack;
    stack.reserve(64);
    std::unordered_set<const SceneNode*> visited;
    visited.reserve(64);

    for (auto it = roots.rbegin(); it != roots.rend(); ++it) {
        if (*it) {
            stack.push_back({it->get(), 0u});
        }
    }
    while (!stack.empty()) {
        const auto [node, depth] = stack.back();
        stack.pop_back();
        if (!node || depth >= maxDepth || !visited.insert(node).second) {
            continue;
        }
        bool descend{true};
        if constexpr (std::is_same_v<std::invoke_result_t<Fn, SceneNode&, uint32_t>, bool>) {
            descend = onNode(*node, depth);
        } else {
            onNode(*node, depth);
        }
        if (descend) {
            for (auto it = node->children.rbegin(); it != node->children.rend(); ++it) {
                if (*it) {
                    stack.push_back({it->get(), depth + 1u});
                }
            }
        }
    }
}

/**
 * @brief Iteratively traverses root nodes while accumulating hierarchical world transforms.
 * @tparam Fn Callable accepting `(const SceneNode&, const glm::mat4& worldMat, uint32_t depth)` and optionally
 *         returning `bool` (`false` prunes the node's children).
 * @param roots Root node span (e.g. `scene.rootNodes`).
 * @param onNode Visitor invoked in pre-order for each unvisited node with its accumulated world transform.
 * @param maxDepth Maximum traversal depth before pruning.
 */
template <typename Fn>
void TraverseSceneTransforms(std::span<const std::shared_ptr<SceneNode>> roots, Fn&& onNode, uint32_t maxDepth = 256u) {
    struct StackEntry {
        const SceneNode* node{nullptr};
        glm::mat4 parentMat{1.0f};
        uint32_t depth{0};
    };
    std::vector<StackEntry> stack;
    stack.reserve(64);
    std::unordered_set<const SceneNode*> visited;
    visited.reserve(64);

    for (auto it = roots.rbegin(); it != roots.rend(); ++it) {
        if (*it) {
            stack.push_back({it->get(), glm::mat4{1.0f}, 0u});
        }
    }
    while (!stack.empty()) {
        const auto entry = stack.back();
        stack.pop_back();
        if (!entry.node || entry.depth >= maxDepth || !visited.insert(entry.node).second) {
            continue;
        }
        const glm::mat4 worldMat{entry.parentMat * entry.node->localTransform};
        bool descend{true};
        if constexpr (std::is_same_v<std::invoke_result_t<Fn, const SceneNode&, const glm::mat4&, uint32_t>, bool>) {
            descend = onNode(*entry.node, worldMat, entry.depth);
        } else {
            onNode(*entry.node, worldMat, entry.depth);
        }
        if (descend) {
            for (auto it = entry.node->children.rbegin(); it != entry.node->children.rend(); ++it) {
                if (*it) {
                    stack.push_back({it->get(), worldMat, entry.depth + 1u});
                }
            }
        }
    }
}

} // namespace bgl::scene

#endif // BGL_SCENE_SCENETRAVERSAL_HPP
