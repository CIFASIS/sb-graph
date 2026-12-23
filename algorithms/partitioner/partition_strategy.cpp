/*****************************************************************************

 This file is part of SBG Partitioner.

 SBG Partitioner is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 SBG Partitioner is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with SBG Partitioner.  If not, see <http://www.gnu.org/licenses/>.

 ******************************************************************************/

#include <bits/stdc++.h>

#include <sbg/set_detail.hpp>

#include "build_sb_graph.hpp"
#include "partition_strategy.hpp"
#include "sbg_partitioner_log.hpp"

#define DEBUG_PARTITION_STRATEGY_ENABLED 0

using namespace std;

using namespace SBG::LIB;
using SBG::LIB::detail::OrderedSet;
using SBG::LIB::detail::SetAccess;
using SBG::LIB::detail::SetAccessKey;

namespace sbg_partitioner {

PartitionBounds get_partition_bounds(const WeightedSBGraph& graph, unsigned number_of_partitions)
{
  const NodeWeight node_weights = graph.get_node_weights();
  const size_t n = get_node_size(graph.V(), node_weights);

  // Weights not stored are 1
  size_t max_weight = 1;
  for (const auto& [_, weight] : node_weights) {
    max_weight = max(max_weight, size_t(weight));
  }

  return {n / number_of_partitions, n % number_of_partitions, max_weight};
}

PartitionStrategyGreedy::PartitionStrategyGreedy(unsigned number_of_partitions, const SBG::LIB::WeightedSBGraph graph)
    : PartitionStrategy(), _number_of_partitions(number_of_partitions), _current_partition(0), _node_weight(graph.get_node_weights())
{
  // get total of nodes by accumulating all interval values
  _total_of_nodes = get_node_size(graph.V(), SBG::LIB::NodeWeight());

  // Each partition is filled up to s, the rest of the weight (r) is spread afterwards
  _expected_size_by_partition = get_partition_bounds(graph, number_of_partitions).s;

  for (unsigned i = 0; i < number_of_partitions; i++) {
    _current_size_by_partition[i] = 0;
  }
}

vector<unsigned> sort_keys_by_value(const map<unsigned, size_t>& current_size_by_partition)
{
  vector<unsigned> keys;
  keys.reserve(current_size_by_partition.size());

  for (const auto& it : current_size_by_partition) {
    keys.push_back(it.first);
  }

  sort(keys.begin(), keys.end(), [&current_size_by_partition](const auto& a, const auto& b) {
    return current_size_by_partition.at(a) < current_size_by_partition.at(b);
  });

  return keys;
}

void PartitionStrategyGreedy::operator()(const Set& node_to_be_added)
{
  SetAccessKey key = SetAccess::key();
#if DEBUG_PARTITION_STRATEGY_ENABLED
  logging::sbg_log << "Adding node " << node << endl;
#endif

  // let's just work with sizes
  map<unsigned, size_t> size_by_partition;
  size_t pending_node_elements = get_node_size(node_to_be_added, SBG::LIB::NodeWeight());
  int node_weight = get_set_cost(node_to_be_added, _node_weight);

  // Fill the partitions up to s, beginning by the lightest ones
  auto keys_sort_by_value = sort_keys_by_value(_current_size_by_partition);
  for (const auto i : keys_sort_by_value) {
    if (_expected_size_by_partition > _current_size_by_partition[i]) {  // nothing to do for now
      auto available = _expected_size_by_partition - _current_size_by_partition[i];
      size_t elements_can_take = available / node_weight;
      elements_can_take = min(pending_node_elements, elements_can_take);
      pending_node_elements -= elements_can_take;
      size_by_partition[i] = elements_can_take * node_weight;
      _current_size_by_partition[i] += size_by_partition[i];
    }
  }

  // Every partition is s or less than one node away from it, so the pending elements are part of the
  // remaining weight (r) or of what did not fit. They are added one by one to the lightest partition: it
  // keeps them under s + r when possible, otherwise they overtake it by less than one node weight.
  while (pending_node_elements > 0) {
    auto lightest = min_element(_current_size_by_partition.begin(), _current_size_by_partition.end(),
                                [](const auto& a, const auto& b) { return a.second < b.second; });
    size_by_partition[lightest->first] += node_weight;
    lightest->second += node_weight;
    pending_node_elements--;
  }

  Set remaining_node = node_to_be_added;
  for (unsigned i = 0; i < _number_of_partitions; i++) {
    if (size_by_partition[i] == 0) {
      continue;
    }

    auto& p = _partitions[i];

    Set node_to_be_added;
    tie(node_to_be_added, remaining_node) = cut_interval_by_dimension(remaining_node, _node_weight, size_by_partition[i]);

    for (const auto& set_piece : key.pieces(get<OrderedSet>(key.impl(node_to_be_added)))) {
      p.insert(key.createSet(OrderedSet(set_piece)));
    }
  }
}

map<unsigned, set<Set, setCompare>> PartitionStrategyGreedy::partitions() const { return _partitions; }

/* PartitionStrategyDistributive */

PartitionStrategyDistributive::PartitionStrategyDistributive(unsigned number_of_partitions, const WeightedSBGraph graph)
    : PartitionStrategy(), _number_of_partitions(number_of_partitions), _nodes(graph.V()), _node_weight(graph.get_node_weights())
{
  for (unsigned i = 0; i < _number_of_partitions; i++) {
    auto p = make_pair(i, 0);
    _current_size_by_partition.insert(p);
  }
}

// Using an unnamed manespace to define functions with internal linkage
namespace {

void add_surplus_sorting_by_value(const map<size_t, size_t>& current_size_by_partition, map<size_t, size_t>& size_by_partition,
                                  size_t surplus)
{
  // Declare vector of pairs
  vector<pair<size_t, size_t>> current_size_by_partition_vector;

  // Copy key-value pair from Map
  // to vector of pairs
  for (auto& it : current_size_by_partition) {
    current_size_by_partition_vector.push_back(it);
  }

  // Sort using comparator function
  sort(current_size_by_partition_vector.begin(), current_size_by_partition_vector.end(),
       [](const pair<size_t, size_t>& a, const pair<size_t, size_t>& b) { return a.second < b.second; });

  // Print the sorted value
  for (const auto& it : current_size_by_partition_vector) {
    // logging::sbg_log << "surplus " << it.first << ", " << size_by_partition[it.first] << endl;
    size_by_partition[it.first]++;
    surplus--;
    if (surplus == 0) {
      break;
    }
  }
}

}  // namespace

void PartitionStrategyDistributive::operator()(const SBG::LIB::Set& node_to_be_added)
{
  SetAccessKey key = SetAccess::key();
#if DEBUG_PARTITION_STRATEGY_ENABLED
  logging::sbg_log << "Adding " << node_to_be_added << " distributively to partitions" << endl;
#endif
  auto s = get_node_size(node_to_be_added, NodeWeight());
  size_t size_by_part = s / _number_of_partitions;
  size_t surplus = s % _number_of_partitions;

  map<size_t, size_t> size_by_partition;

  for (const auto [i, p] : _current_size_by_partition) {
    size_by_partition[i] = size_by_part;
  }

  if (surplus > 0) {
    add_surplus_sorting_by_value(_current_size_by_partition, size_by_partition, surplus);
  }

  Set remaining_nodes = node_to_be_added;
  for (const auto [i, n] : size_by_partition) {
#if DEBUG_PARTITION_STRATEGY_ENABLED
    logging::sbg_log << "For partition " << i << " size: " << n << endl;
#endif
    if (size_by_partition[i] == 0) {
      continue;
    }
    auto& p = _partitions[i];

    Set temp_node;
    tie(temp_node, remaining_nodes) = cut_interval_by_dimension(remaining_nodes, NodeWeight(), size_by_partition[i]);
#if DEBUG_PARTITION_STRATEGY_ENABLED
    logging::sbg_log << "About to add " << temp_node << " to " << i << ", remaining: " << remaining_nodes << endl;
#endif
    for (const auto& set_piece : key.pieces(get<OrderedSet>(key.impl(temp_node)))) {
      p.insert(key.createSet(OrderedSet(set_piece)));
    }
    _current_size_by_partition[i] += get_node_size(temp_node, _node_weight);
  }
}

map<unsigned, set<Set, setCompare>> PartitionStrategyDistributive::partitions() const { return _partitions; }

ostream& operator<<(ostream& os, const PartitionStrategy& pgraph)
{
  for (const auto& [id, interval] : pgraph.partitions()) {
    os << id << ": ";
    for (const auto& i : interval) {
      os << i << " ";
    }
    os << endl;
  }

  return os;
}

}  // namespace sbg_partitioner
