/*****************************************************************************

    This file is part of SBG Library.

    SBG Library is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    SBG Library is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with SBG Library.  If not, see <http://www.gnu.org/licenses/>.

******************************************************************************/

#include <gtest/gtest.h>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <map>
#include <numeric>

#include <algorithms/partitioner/build_sb_graph.hpp>
#include <algorithms/partitioner/communication_cost.hpp>
#include <algorithms/partitioner/kernighan_lin_partitioner.hpp>
#include <algorithms/partitioner/partition_graph.hpp>
#include <algorithms/partitioner/partition_metrics_api.hpp>
#include <algorithms/partitioner/partition_strategy.hpp>

/// @file parser_test.cpp
///

using namespace SBG::LIB;
using SBG::LIB::detail::Interval;
using SBG::LIB::detail::MultiDimInter;
using namespace sbg_partitioner;

/// @addtogroup SBGraphParserTests
/// @{
class PartitionerTests : public testing::TestWithParam<const char*> {};

static const std::string PARTITIONER_DATA_DIR = "../../partitioner/data/";

const std::string get_full_file_name(const std::string json_file)
{
  const std::string FULL_FILE_NAME = PARTITIONER_DATA_DIR + json_file;
  return FULL_FILE_NAME;
}

/**
 * @brief It creates a set based graph out of `filename` and compare its content
 * with the arguments. The purpose of this function is mainly to avoid code
 * repetition while testing the creation of different sb graphs.
 *
 * @param filename the algorithm input, used to build the sb graph.
 * @param node_intervals the domain intervals.
 * @param lhs_map_domain lhs map domain.
 * @param lhs_map_exps lhs map expresions.
 * @param rhs_map_domain rhs map domain.
 * @param rhs_map_exps rhs map expresions.
 */
static void test_create_sb_graph(const std::string& filename, const std::vector<Set>& node_intervals,
                                 const std::vector<Set>& lhs_map_domain, const std::vector<Expression>& lhs_map_exps,
                                 const std::vector<Set>& rhs_map_domain, const std::vector<Expression>& rhs_map_exps)
{
  auto sb_graph = sbg_partitioner::build_sb_graph(filename);

  // create nodes of the expected graph
  auto expected_nodes = Set();
  for (const auto& n : node_intervals) {
    expected_nodes = expected_nodes.cup(n);
  }
  EXPECT_EQ(expected_nodes, sb_graph.V());

  // create edges of the expected graph through its maps
  PWMap lhs_maps = PWMap();
  for (size_t i = 0; i < lhs_map_domain.size(); i++) {
    lhs_maps.insert(Map(lhs_map_domain[i], lhs_map_exps[i]));
  }

  PWMap rhs_maps = PWMap();
  for (size_t i = 0; i < rhs_map_domain.size(); i++) {
    rhs_maps.insert(Map(rhs_map_domain[i], rhs_map_exps[i]));
  }

  // test edges are correct
  EXPECT_EQ(true, lhs_maps.domain() == sb_graph.E());
  EXPECT_EQ(true, rhs_maps.domain() == sb_graph.E());

  //// test that maps are as expected
  EXPECT_EQ(true, lhs_maps == sb_graph.map1());
  EXPECT_EQ(true, rhs_maps == sb_graph.map2());
}

TEST(create_sb_graph, PartitionerTests)
{
  test_create_sb_graph(
      get_full_file_name("air_conditioners_1000.json"), {Set(0, 1, 999), Set(1000, 1, 1999), Set(2000, 1, 2999), Set(3000, 1, 3999)},
      {Set(4000, 1, 4999), Set(5000, 1, 5999), Set(6000, 1, 6999), Set(7000, 1, 7999)},
      {Expression(Rational(1), -3000), Expression(Rational(1), -2000), Expression(Rational(1), -6000), Expression(Rational(1), -5000)},
      {Set(4000, 1, 4999), Set(5000, 1, 5999), Set(6000, 1, 6999), Set(7000, 1, 7999)},
      {Expression(Rational(1), -4000), Expression(Rational(1), -5000), Expression(Rational(1), -5000), Expression(Rational(1), -6000)});

  test_create_sb_graph(get_full_file_name("advection.json"), {Set(0, 1, 0), Set(1, 1, 99)}, {Set(100, 1, 100), Set(101, 1, 198)},
                       {Expression(Rational(0), 0), Expression(Rational(1), -100)}, {Set(100, 1, 100), Set(101, 1, 198)},
                       {Expression(Rational(1), -99), Expression(Rational(1), -99)});

  // 2D: the four nodes define the same variable u, so they are flattened to the same array
  // u[1:100]x[1:100]. Every dimension is shifted so it begins in 0 (input is 1-based).
  auto box = [](Int lo_0, Int hi_0, Int lo_1, Int hi_1) { return Set(lo_0, 1, hi_0).cartesianProduct(Set(lo_1, 1, hi_1)); };
  auto exp_2d = [](Int slope_0, Int offset_0, Int slope_1, Int offset_1) {
    return Expression(Rational(slope_0), offset_0).cartesianProduct(Expression(Rational(slope_1), offset_1));
  };
  const std::vector<Set> advection_2D_edges = {box(100, 100, 0, 0), box(101, 198, 0, 0),  box(199, 199, 0, 0),  box(200, 200, 1, 98),
                                               box(201, 299, 0, 0), box(300, 398, 1, 98), box(399, 399, 1, 99), box(400, 497, 1, 99)};
  test_create_sb_graph(get_full_file_name("advection2D.json"), {box(0, 99, 0, 99)}, advection_2D_edges,
                       {exp_2d(0, 0, 0, 0), exp_2d(1, -100, 0, 0), exp_2d(0, 0, 0, 0), exp_2d(0, 0, 1, 0), exp_2d(1, -200, 0, 0),
                        exp_2d(1, -299, 1, 0), exp_2d(0, 0, 1, 0), exp_2d(1, -399, 1, 0)},
                       advection_2D_edges,
                       {exp_2d(1, -99, 0, 0), exp_2d(1, -99, 0, 0), exp_2d(0, 0, 1, 1), exp_2d(0, 0, 1, 1), exp_2d(1, -200, 1, 1),
                        exp_2d(1, -299, 1, 1), exp_2d(1, -398, 1, 0), exp_2d(1, -398, 1, 0)});
}

TEST(weights, PartitionerTests)
{
  auto sb_graph = sbg_partitioner::build_sb_graph(get_full_file_name("weighted_two_nodes.json"));

  // x -> [0:9] with weight 2, y -> [10:19] with weight 5
  EXPECT_EQ(sb_graph.V(), Set(0, 1, 19));
  const auto node_weights = sb_graph.get_node_weights();
  EXPECT_EQ(node_weights.size(), 2);
  EXPECT_EQ(sb_graph.get_node_weight(Set(0, 1, 9)), 2);
  EXPECT_EQ(sb_graph.get_node_weight(Set(10, 1, 19)), 5);

  // y[i] uses x[i] -> [20:29] and x[i-1] -> [30:38], both defined by node 1 with cost 2
  EXPECT_EQ(sb_graph.E(), Set(20, 1, 38));
  const auto edge_costs = sb_graph.get_edge_costs();
  EXPECT_EQ(edge_costs.size(), 2);
  EXPECT_EQ(sb_graph.get_edge_cost(Set(20, 1, 29)), 2);
  EXPECT_EQ(sb_graph.get_edge_cost(Set(30, 1, 38)), 2);
}

TEST(initial_partition, PartitionerTests)
{
  auto sb_graph = sbg_partitioner::build_sb_graph(get_full_file_name("air_conditioners_1000.json"));

  constexpr bool enable_multithreading = false;
  sbg_partitioner::PartitionMap partition =
      sbg_partitioner::best_initial_partition(sb_graph, 4, sbg_partitioner::InitialPartitionStrategy::ALL, enable_multithreading);

  auto expected_distributed_pre_order_0 = Set();
  expected_distributed_pre_order_0 = expected_distributed_pre_order_0.cup(Set(0, 1, 249));
  expected_distributed_pre_order_0 = expected_distributed_pre_order_0.cup(Set(1000, 1, 1249));
  expected_distributed_pre_order_0 = expected_distributed_pre_order_0.cup(Set(2000, 1, 2249));
  expected_distributed_pre_order_0 = expected_distributed_pre_order_0.cup(Set(3000, 1, 3249));
  Set partition_0 = sbg_partitioner::from_vector(partition.at(0));
  EXPECT_EQ(expected_distributed_pre_order_0, partition_0);

  auto expected_distributed_pre_order_1 = Set();
  expected_distributed_pre_order_1 = expected_distributed_pre_order_1.cup(Set(250, 1, 499));
  expected_distributed_pre_order_1 = expected_distributed_pre_order_1.cup(Set(1250, 1, 1499));
  expected_distributed_pre_order_1 = expected_distributed_pre_order_1.cup(Set(2250, 1, 2499));
  expected_distributed_pre_order_1 = expected_distributed_pre_order_1.cup(Set(3250, 1, 3499));
  Set partition_1 = sbg_partitioner::from_vector(partition.at(1));
  EXPECT_EQ(expected_distributed_pre_order_1, partition_1);

  auto expected_distributed_pre_order_2 = Set();
  expected_distributed_pre_order_2 = expected_distributed_pre_order_2.cup(Set(500, 1, 749));
  expected_distributed_pre_order_2 = expected_distributed_pre_order_2.cup(Set(1500, 1, 1749));
  expected_distributed_pre_order_2 = expected_distributed_pre_order_2.cup(Set(2500, 1, 2749));
  expected_distributed_pre_order_2 = expected_distributed_pre_order_2.cup(Set(3500, 1, 3749));
  Set partition_2 = sbg_partitioner::from_vector(partition.at(2));
  EXPECT_EQ(expected_distributed_pre_order_2, partition_2);

  auto expected_distributed_pre_order_3 = Set();
  expected_distributed_pre_order_3 = expected_distributed_pre_order_3.cup(Set(750, 1, 999));
  expected_distributed_pre_order_3 = expected_distributed_pre_order_3.cup(Set(1750, 1, 1999));
  expected_distributed_pre_order_3 = expected_distributed_pre_order_3.cup(Set(2750, 1, 2999));
  expected_distributed_pre_order_3 = expected_distributed_pre_order_3.cup(Set(3750, 1, 3999));
  Set partition_3 = sbg_partitioner::from_vector(partition.at(3));
  EXPECT_EQ(expected_distributed_pre_order_3, partition_3);

  sbg_partitioner::get_communication_cost().clear_communication_cache();
}

/// Weight of each part of the initial partition built by `strategy`. It also checks that the parts are
/// disjoint and that their union is the set of nodes of the graph.
static std::vector<size_t> initial_partition_weights(SBG::LIB::WeightedSBGraph& graph, unsigned number_of_partitions,
                                                     sbg_partitioner::InitialPartitionStrategy strategy)
{
  constexpr bool enable_multithreading = false;
  constexpr bool create_comm_cost = false;
  auto partitions = sbg_partitioner::best_initial_partition(graph, number_of_partitions, strategy, enable_multithreading, create_comm_cost);
  EXPECT_EQ(partitions.size(), number_of_partitions);

  std::vector<size_t> weights;
  Set all_nodes;
  for (const auto& partition : partitions) {
    Set nodes = sbg_partitioner::from_vector(partition);
    EXPECT_TRUE(nodes.intersection(all_nodes).isEmpty());
    all_nodes = all_nodes.cup(nodes);
    weights.push_back(sbg_partitioner::get_node_size(nodes, graph.get_node_weights()));
  }
  EXPECT_EQ(all_nodes, graph.V());

  return weights;
}

static const std::vector<sbg_partitioner::InitialPartitionStrategy> INITIAL_PARTITION_STRATEGIES = {
    sbg_partitioner::InitialPartitionStrategy::DFS_DISTRIBUTIVE_PREORDER,
    sbg_partitioner::InitialPartitionStrategy::DFS_DISTRIBUTIVE_POSTORDER, sbg_partitioner::InitialPartitionStrategy::DFS_GREEDY_PREORDER,
    sbg_partitioner::InitialPartitionStrategy::DFS_GREEDY_POSTORDER};

TEST(partition_bounds, PartitionerTests)
{
  // x: 10 nodes of weight 2, y: 10 nodes of weight 5, so n = 70
  auto sb_graph = sbg_partitioner::build_sb_graph(get_full_file_name("weighted_two_nodes.json"));

  auto bounds = sbg_partitioner::get_partition_bounds(sb_graph, 4);
  EXPECT_EQ(bounds.s, 17);
  EXPECT_EQ(bounds.r, 2);
  EXPECT_EQ(bounds.max_weight, 5);

  bounds = sbg_partitioner::get_partition_bounds(sb_graph, 7);
  EXPECT_EQ(bounds.s, 10);
  EXPECT_EQ(bounds.r, 0);

  // Without weights, n = |V|
  auto unweighted_graph = sbg_partitioner::build_sb_graph(get_full_file_name("advection.json"));
  bounds = sbg_partitioner::get_partition_bounds(unweighted_graph, 3);
  EXPECT_EQ(bounds.s, 33);
  EXPECT_EQ(bounds.r, 1);
  EXPECT_EQ(bounds.max_weight, 1);
}

TEST(balanced_initial_partition, PartitionerTests)
{
  // Being n = w(V) = s * k + r, each part must weigh s <= w(P_i) <= s + r. When a node weighs more than one,
  // that may not be possible since nodes are not split, so each part may be one node weight W away:
  // s - W < w(P_i) <= s + max(r, W).
  const std::vector<std::string> files = {"advection.json",          "advection2D.json",           "air_conditioners_1000.json",
                                          "weighted_two_nodes.json", "weighted_partitioning.json", "weighted_heavy_nodes.json"};
  for (const auto& file : files) {
    auto sb_graph = sbg_partitioner::build_sb_graph(get_full_file_name(file));
    for (unsigned k : {2, 3, 4, 7, 8}) {
      const auto [s, r, max_weight] = sbg_partitioner::get_partition_bounds(sb_graph, k);
      for (auto strategy : INITIAL_PARTITION_STRATEGIES) {
        const std::string label = file + ", k = " + std::to_string(k) + ", strategy " + std::to_string(strategy);
        const auto weights = initial_partition_weights(sb_graph, k, strategy);
        EXPECT_EQ(std::accumulate(weights.begin(), weights.end(), size_t(0)), s * k + r) << label;
        for (size_t w : weights) {
          if (max_weight == 1) {
            EXPECT_GE(w, s) << label;
            EXPECT_LE(w, s + r) << label;
          } else {
            EXPECT_GT(w + max_weight, s) << label;
            EXPECT_LE(w, s + std::max(r, max_weight)) << label;
          }
        }
      }
    }
  }
}

TEST(balanced_initial_partition_heavy_nodes, PartitionerTests)
{
  // 19 nodes of weight 3, n = 57. No partition satisfies the strict bounds, since every part is a multiple of 3:
  // k = 2: [28, 29], k = 3: [19, 19], k = 4: [14, 15]. The parts must be as close as possible to them.
  auto sb_graph = sbg_partitioner::build_sb_graph(get_full_file_name("weighted_heavy_nodes.json"));
  const std::map<unsigned, std::vector<size_t>> expected = {{2, {27, 30}}, {3, {18, 18, 21}}, {4, {12, 15, 15, 15}}};
  for (const auto& [k, expected_weights] : expected) {
    for (auto strategy : INITIAL_PARTITION_STRATEGIES) {
      auto weights = initial_partition_weights(sb_graph, k, strategy);
      std::sort(weights.begin(), weights.end());
      EXPECT_EQ(weights, expected_weights) << "k = " << k << ", strategy " << strategy;
    }
  }
}

static void test_partitioning(const std::string& filename, int number_of_partitions)
{
  auto sb_graph = sbg_partitioner::build_sb_graph(filename);
  constexpr bool enable_multithreading = false;
  auto partitions = sbg_partitioner::best_initial_partition(sb_graph, number_of_partitions, sbg_partitioner::InitialPartitionStrategy::ALL,
                                                            enable_multithreading);
  sbg_partitioner::kl_sbg_imbalance_partitioner(sb_graph, partitions, 0.0, enable_multithreading);

  sbg_partitioner::sanity_check(sb_graph, partitions, number_of_partitions);

  // clear cache after running it
  sbg_partitioner::get_communication_cost().clear_communication_cache();
}

TEST(partitioning, PartitionerTests)
{
  test_partitioning(get_full_file_name("advection.json"), 2);
  test_partitioning(get_full_file_name("advection.json"), 4);
  test_partitioning(get_full_file_name("advection.json"), 8);

  test_partitioning(get_full_file_name("air_conditioners_1000.json"), 2);
  test_partitioning(get_full_file_name("air_conditioners_1000.json"), 4);
  test_partitioning(get_full_file_name("air_conditioners_1000.json"), 8);

  test_partitioning(get_full_file_name("air_conditioners_cont_4_1000.json"), 4);
}

TEST(best_initial_partition_by_cost, PartitionerTests)
{
  // Among the initial partitions, the best one is the cheapest by edge cost
  constexpr bool enable_multithreading = false;
  for (const std::string file : {"weighted_two_nodes.json", "weighted_partitioning.json", "weighted_heavy_nodes.json", "advection.json"}) {
    auto sb_graph = sbg_partitioner::build_sb_graph(get_full_file_name(file));
    for (unsigned k : {2, 3, 4}) {
      auto best =
          sbg_partitioner::best_initial_partition(sb_graph, k, sbg_partitioner::InitialPartitionStrategy::ALL, enable_multithreading);
      const int best_cost = sbg_partitioner::metrics::edge_cut(best, sb_graph);
      sbg_partitioner::get_communication_cost().clear_communication_cache();

      for (auto strategy : INITIAL_PARTITION_STRATEGIES) {
        constexpr bool create_comm_cost = false;
        auto partition = sbg_partitioner::best_initial_partition(sb_graph, k, strategy, enable_multithreading, create_comm_cost);
        EXPECT_LE(best_cost, sbg_partitioner::metrics::edge_cut(partition, sb_graph)) << file << ", k = " << k << ", strategy " << strategy;
      }
    }
  }
}

TEST(edge_set_cost, PartitionerTests)
{
  // Edges not stored cost 1
  const EdgeCost edge_costs = {{Set(20, 1, 29), 2}, {Set(40, 1, 49), 7}};
  EXPECT_EQ(sbg_partitioner::get_edge_set_cost(Set(), edge_costs), 0);
  EXPECT_EQ(sbg_partitioner::get_edge_set_cost(Set(20, 1, 29), edge_costs), 20);
  EXPECT_EQ(sbg_partitioner::get_edge_set_cost(Set(30, 1, 39), edge_costs), 10);

  // A piece spanning edges with different costs counts each edge with its own cost
  EXPECT_EQ(sbg_partitioner::get_edge_set_cost(Set(25, 1, 34), edge_costs), 5 * 2 + 5);
  EXPECT_EQ(sbg_partitioner::get_edge_set_cost(Set(25, 1, 44), edge_costs), 5 * 2 + 10 + 5 * 7);
  EXPECT_EQ(sbg_partitioner::get_edge_set_cost(Set(20, 1, 24).cup(Set(45, 1, 49)), edge_costs), 5 * 2 + 5 * 7);
}

/// Runs KL refinement on the initial partition built by `strategy`. Swapped nodes must weigh the same, so
/// the weight of each partition does not change, and the cost of the edge cut must not increase.
static void test_weighted_refinement(const std::string& filename, unsigned number_of_partitions,
                                     sbg_partitioner::InitialPartitionStrategy strategy)
{
  const std::string label = filename + ", k = " + std::to_string(number_of_partitions) + ", strategy " + std::to_string(strategy);
  auto sb_graph = sbg_partitioner::build_sb_graph(get_full_file_name(filename));
  constexpr bool enable_multithreading = false;
  auto partitions = sbg_partitioner::best_initial_partition(sb_graph, number_of_partitions, strategy, enable_multithreading);

  auto partition_weights = [&sb_graph](const PartitionMap& partitions) {
    std::vector<size_t> weights;
    for (const auto& partition : partitions) {
      weights.push_back(sbg_partitioner::get_partition_size(partition, sb_graph.get_node_weights()));
    }
    return weights;
  };
  const auto initial_weights = partition_weights(partitions);
  const int initial_edge_cut = sbg_partitioner::metrics::edge_cut(partitions, sb_graph);

  sbg_partitioner::kl_sbg_imbalance_partitioner(sb_graph, partitions, 0.0, enable_multithreading);

  sbg_partitioner::sanity_check(sb_graph, partitions, number_of_partitions);
  EXPECT_EQ(partition_weights(partitions), initial_weights) << label;
  EXPECT_LE(sbg_partitioner::metrics::edge_cut(partitions, sb_graph), initial_edge_cut) << label;

  // clear cache after running it
  sbg_partitioner::get_communication_cost().clear_communication_cache();
}

TEST(weighted_refinement, PartitionerTests)
{
  for (const std::string file : {"weighted_two_nodes.json", "weighted_partitioning.json", "weighted_heavy_nodes.json", "advection.json"}) {
    for (unsigned k : {2, 3, 4}) {
      for (auto strategy : INITIAL_PARTITION_STRATEGIES) {
        test_weighted_refinement(file, k, strategy);
      }
    }
  }
}

namespace {

Set make_set(const std::vector<std::vector<std::tuple<int, int, int>>>& pieces)
{
  Set s;
  for (const auto& piece : pieces) {
    MultiDimInter mdi;
    for (const auto& [lo, step, hi] : piece) {
      mdi.emplaceBack(Interval(lo, step, hi));
    }
    s = s.cup(sbg_partitioner::to_set(mdi));
  }
  return s;
}

// Compares sets by element content, not by piece layout, since cup/difference may fragment pieces.
void expect_same_set(const Set& actual, const Set& expected, const std::string& label)
{
  EXPECT_TRUE(actual.difference(expected).isEmpty()) << label << ": actual has elements not in expected: " << actual.difference(expected);
  EXPECT_TRUE(expected.difference(actual).isEmpty()) << label << ": expected has elements not in actual: " << expected.difference(actual);
}

void check_cut(const Set& input, size_t size, const Set& expected_taken, const Set& expected_remaining, const std::string& label)
{
  auto [taken, remaining] = cut_interval_by_dimension(input, NodeWeight(), size);
  expect_same_set(taken, expected_taken, label + " taken");
  expect_same_set(remaining, expected_remaining, label + " remaining");
  EXPECT_TRUE(taken.intersection(remaining).isEmpty()) << label << ": taken and remaining overlap";
  expect_same_set(taken.cup(remaining), input, label + " union");
  EXPECT_EQ(taken.cardinal(), expected_taken.cardinal()) << label << " taken cardinal";
  EXPECT_EQ(remaining.cardinal(), expected_remaining.cardinal()) << label << " remaining cardinal";
}

}  // namespace

TEST(cut_interval_by_dimension, PartitionerTests)
{
  // 1-D: take 4 from [0:9].
  check_cut(make_set({{{0, 1, 9}}}), 4, make_set({{{0, 1, 3}}}), make_set({{{4, 1, 9}}}), "1D");

  // 2-D: take 10 from [0:2]x[0:3] -> {[0:1]x[0:3], [2:2]x[0:1]}, remaining {[2:2]x[2:3]}.
  check_cut(make_set({{{0, 1, 2}, {0, 1, 3}}}), 10, make_set({{{0, 1, 1}, {0, 1, 3}}, {{2, 1, 2}, {0, 1, 1}}}),
            make_set({{{2, 1, 2}, {2, 1, 3}}}), "2D");

  // 3-D: take 17 from [0:1]x[0:2]x[0:3] (cardinal 24).
  check_cut(make_set({{{0, 1, 1}, {0, 1, 2}, {0, 1, 3}}}), 17,
            make_set({{{0, 1, 0}, {0, 1, 2}, {0, 1, 3}}, {{1, 1, 1}, {0, 1, 0}, {0, 1, 3}}, {{1, 1, 1}, {1, 1, 1}, {0, 1, 0}}}),
            make_set({{{1, 1, 1}, {1, 1, 1}, {1, 1, 3}}, {{1, 1, 1}, {2, 1, 2}, {0, 1, 3}}}), "3D");

  // Multi-piece 2-D (lex-ordered pieces): first full, second partially cut.
  check_cut(make_set({{{0, 1, 1}, {0, 1, 1}}, {{5, 1, 6}, {0, 1, 1}}}), 6, make_set({{{0, 1, 1}, {0, 1, 1}}, {{5, 1, 5}, {0, 1, 1}}}),
            make_set({{{6, 1, 6}, {0, 1, 1}}}), "multi-piece 2D");

  // Interleaved pieces (partial remainder sorts after a later untouched piece — exercises the sort before OrderedSet).
  check_cut(make_set({{{0, 1, 1}, {0, 1, 1}}, {{0, 1, 1}, {5, 1, 6}}}), 3, make_set({{{0, 1, 0}, {0, 1, 1}}, {{1, 1, 1}, {0, 1, 0}}}),
            make_set({{{0, 1, 1}, {5, 1, 6}}, {{1, 1, 1}, {1, 1, 1}}}), "interleaved pieces");

  // Edge: size == 0.
  Set input_edge = make_set({{{0, 1, 2}, {0, 1, 3}}});
  check_cut(input_edge, 0, Set(), input_edge, "size==0");

  // Edge: size >= cardinal.
  check_cut(input_edge, input_edge.cardinal(), input_edge, Set(), "size==cardinal");
  check_cut(input_edge, input_edge.cardinal() + 42, input_edge, Set(), "size>cardinal");
}
