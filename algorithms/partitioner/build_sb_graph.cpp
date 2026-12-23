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

#include <cassert>
#include <fstream>
#include <iostream>
#include <limits>
#include <list>
#include <map>
#include <optional>
#include <rapidjson/document.h>
#include <rapidjson/pointer.h>
#include <rapidjson/istreamwrapper.h>
#include <set>
#include <vector>
#include <sbgraph/detail/util/defs.hpp>
#include <sbg/set_detail.hpp>
#include <util/logger.hpp>

#include "build_sb_graph.hpp"
#include "partition_graph.hpp"
#include "sbg_partitioner_log.hpp"
#include "weighted_sb_graph.hpp"

#define CHECK_1_N_REL 0

using namespace rapidjson;
using namespace std;

using namespace SBG::LIB;
using SBG::LIB::detail::ExpressionImpl;
using SBG::LIB::detail::Interval;
using SBG::LIB::detail::LinearExpr;
using SBG::LIB::detail::MultiDimInter;
using SBG::LIB::detail::OrderedSet;
using SBG::LIB::detail::SetAccess;
using SBG::LIB::detail::SetAccessKey;
using namespace SBG::Util;

namespace sbg_partitioner {

// Using an unnamed namespace to define functions with internal linkage
namespace {

/// Builds an expression from its linear expressions, one per dimension.
Expression to_expression(const ExpressionImpl& exps)
{
  if (exps.empty()) {
    return Expression();
  }

  Expression expression(exps.front().slope(), exps.front().offset());
  for (size_t i = 1; i < exps.size(); i++) {
    expression = expression.cartesianProduct(Expression(exps[i].slope(), exps[i].offset()));
  }

  return expression;
}

struct Var {
  string id;
  vector<pair<Int, Int>> exps;
  list<int> defs;
  unsigned cost = 1;
};

std::ostream& operator<<(std::ostream& os, const Var& var)
{
  os << "id: \"" << var.id << "\"";

  os << ", exps: ";
  for (const auto& exp : var.exps) {
    os << "[" << exp.first << ", " << exp.second << "]";
  }

  os << ", defs:";
  for (const auto& v : var.defs) {
    os << " " << v;
  }

  os << " cost: " << var.cost;

  return os;
}

struct Node {
  int id;
  optional<int> weight;  // weight of the variable it defines, unset if the input does not give it
  vector<pair<int, int>> intervals;
  vector<Var> rhs;
  vector<Var> lhs;

  Node(int id, optional<int> weight, vector<pair<int, int>>&& intervals, vector<Var>&& rhs, vector<Var>&& lhs)
      : id(id), weight(weight), intervals(intervals), rhs(rhs), lhs(lhs)
  {
  }
};

[[maybe_unused]] std::ostream& operator<<(std::ostream& os, const Node& node)
{
  os << "id: \"" << node.id << "\" " << endl;

  os << "weight: ";
  if (node.weight) {
    os << *node.weight;
  } else {
    os << "-";
  }
  os << endl;

  os << "intervals: ";
  for (const auto& interval : node.intervals) {
    os << "[" << interval.first << ", " << interval.second << "] ";
  }

  os << endl << "lhs: ";
  for (const auto& l : node.lhs) {
    os << l << "; ";
  }

  os << "\b " << endl << "rhs: ";
  for (const auto& r : node.rhs) {
    os << r << "; ";
  }
  os << "\b " << endl;

  return os;
}

/// This funcion takes a json array and returns a list of parsed variable objects (Var)
vector<Var> read_var_object(const rapidjson::Value& var_array)
{
  vector<Var> vars;
  vars.reserve(var_array.GetArray().Size());
  for (const auto& value : var_array.GetArray()) {
    assert(value.HasMember("id") and value["id"].IsString());
    string id = value["id"].GetString();

    assert(value.HasMember("exp") and value["exp"].IsArray());
    auto expressions = value["exp"].GetArray();

    vector<pair<Int, Int>> exps;
    // assert(expressions.Size() == 1 and "this is just for testing air conditioner example!!");
    for (const auto& exp_array : expressions) {
      assert(exp_array.IsArray());
      const auto expression = exp_array.GetArray();

      assert(expression.Size() == 2 and "Size of expression object is not as expected");

      int exp_a = expression[0].GetInt();
      int exp_b = expression[1].GetInt();

      exps.emplace_back(exp_a, exp_b);
    }

    auto def_object = value["defs"].GetArray();
    list<int> defs;
    for (const auto& def : def_object) {
      defs.push_back(def.GetInt());
    }

    Var var = Var{id, exps, defs};

    if (value.HasMember("cost")) {
      unsigned weight = value["cost"].GetUint();
      var.cost = weight;
    }

    vars.push_back(var);
  }

  return vars;
}

/// This funcion takes a json object and returns a list of parsed node objects (Node)
/// and its id as key/value.
map<int, Node> create_node_objects_from_json(const Document& document)
{
  auto nodes_array = document["nodes"].GetArray();
  map<int, Node> nodes;
  for (const auto& node : nodes_array) {
    assert(node.HasMember("id") and node["id"].IsInt());
    unsigned id = node["id"].GetInt();

    optional<int> node_weight;  // unset, the weight of its variable is resolved when creating the set of nodes
    if (node.HasMember("weight")) {
      assert(node["weight"].IsInt());
      node_weight = node["weight"].GetInt();
    }

    string error_msg = "Interval " + to_string(id) + " format is wrong";
    assert(node.HasMember("interval") and node["interval"].IsArray() and error_msg.c_str());

    auto node_intervals = node["interval"].GetArray();

    vector<pair<int, int>> intervals;
    intervals.reserve(node_intervals.Size());
    for (const auto& interval : node_intervals) {
      assert(interval.IsArray() and interval.Size() == 2);

      int interval_start = int(interval[0].GetInt());
      int interval_end = int(interval[1].GetInt());

      intervals.push_back(make_pair(interval_start, interval_end));
    }

    vector<Var> rhs = read_var_object(node["rhs"]);
    vector<Var> lhs = read_var_object(node["lhs"]);

    Node node_element = Node{int(id), node_weight, std::move(intervals), std::move(rhs), std::move(lhs)};

    nodes.insert({node_element.id, node_element});
  }

  for (const auto& [i, n] : nodes) {
    logging::sbg_log << n << endl;
  }
  logging::sbg_log << endl;

  return nodes;
}

/// Returns the linear expressions (one per dimension) of a variable
ExpressionImpl get_var_expression(const Var& var)
{
  ExpressionImpl exp;
  for (const auto& [slope, offset] : var.exps) {
    exp.push_back(LinearExpr(Rational(slope, 1), Rational(offset, 1)));
  }

  return exp;
}

template <typename Set>
Set get_node_domain(Node node)
{
  SetAccessKey key = SetAccess::key();
  // Domain of the node candidate
  MultiDimInter node_set_piece;
  for (const auto& node_interval : node.intervals) {
    Interval interval(node_interval.first, 1, node_interval.second);
    node_set_piece.emplaceBack(interval);
  }
  Set node_intervals = key.createSet(OrderedSet(node_set_piece));

  return node_intervals;
}

/// Returns the elements of the variable array defined by a node, that is, the image of its
/// first left hand side variable expression.
Set get_lhs_image(const Node& node) { return Map(get_node_domain<Set>(node), to_expression(get_var_expression(node.lhs[0]))).image(); }

/// Returns the minimum and maximum values of the dimension `dim` among all pieces of `set`
pair<Int, Int> get_dimension_bounds(const Set& set, size_t dim)
{
  SetAccessKey key = SetAccess::key();

  Int min_value = numeric_limits<Int>::max();
  Int max_value = numeric_limits<Int>::min();
  for (const MultiDimInter& piece : key.pieces(get<OrderedSet>(key.impl(set)))) {
    min_value = min(min_value, piece[dim].begin());
    max_value = max(max_value, piece[dim].end());
  }

  return {min_value, max_value};
}

/// Creates a set of nodes, taking into accout the offset of each one to avoid collisions.
/// Nodes are grouped by the id of their first left hand side variable: nodes defining the same
/// variable belong to the same array, so they are flattened to the same set of intervals (the
/// image of their left hand side expressions). Only the first dimension is shifted per array:
/// two boxes that are disjoint in one dimension are disjoint. The other dimensions are shifted by
/// the same amount for every array (dimension_offsets), so they begin in 0 and keep their relative
/// positions.
/// The weight belongs to the variable: nodes of the same variable without weight take the one given
/// by the others, and if none gives it, it is 1. Arrays with weight 1 are not stored, since it is
/// the default value.
tuple<Set, NodeWeight> create_set_of_nodes(const map<int, Node>& nodes, map<int, int>& node_offsets, vector<int>& dimension_offsets,
                                           int& max_value)
{
  // Group nodes by variable, keeping the order in which variables appear
  vector<pair<string, Set>> arrays;          // variable id and its elements
  map<string, vector<int>> nodes_by_var;     // node ids of each variable
  map<string, optional<int>> weight_by_var;  // weight of each variable
  for (const auto& [id, node] : nodes) {
    const string& var_id = node.lhs[0].id;
    Set image = get_lhs_image(node);

    if (node.weight) {
      optional<int>& var_weight = weight_by_var[var_id];
      assert((not var_weight or *var_weight == *node.weight) and "Nodes of the same variable have different weights");
      var_weight = node.weight;
    }

    auto it = find_if(arrays.begin(), arrays.end(), [&var_id](const auto& array) { return array.first == var_id; });
    if (it == arrays.end()) {
      arrays.push_back({var_id, image});
    } else {
      it->second = it->second.cup(image);
    }
    nodes_by_var[var_id].push_back(id);
  }

  // Look for the minimum value of each dimension (but the first one) among all arrays
  const size_t arity = nodes.cbegin()->second.intervals.size();
  dimension_offsets.assign(arity, 0);
  for (size_t i = 1; i < arity; i++) {
    Int min_value = numeric_limits<Int>::max();
    for (const auto& [_, elements] : arrays) {
      min_value = min(min_value, get_dimension_bounds(elements, i).first);
    }
    dimension_offsets[i] = -min_value;
  }

  // We start to build out set of intervals from 0
  int current_max = 0;
  Set node_set;
  NodeWeight weights;
  for (const auto& [var_id, elements] : arrays) {
    // Create an offset for each array, we want that each one has its own domain.
    auto [begin, end] = get_dimension_bounds(elements, 0);
    int offset = current_max - begin;
    for (int id : nodes_by_var.at(var_id)) {
      node_offsets[id] = offset;
    }

    // udpate max value
    current_max += end - begin + 1;

    vector<Int> translation(dimension_offsets.begin(), dimension_offsets.end());
    translation[0] = offset;
    Set array = elements.translate(IntTuple(translation.begin(), translation.end()));
    // Join the pieces of the array (e.g. borders and interior of a grid). Each array is compacted on
    // its own, so different arrays stay as different pieces.
    array.compact();
    logging::sbg_log << "Defining array " << var_id << " " << elements << " -> " << array << endl;

    int weight = weight_by_var[var_id].value_or(1);
    if (weight != 1) {
      weights.insert({array, weight});
    }

    node_set = node_set.cup(array);
  }

  // We save max value so edge domain will not collide with node domain
  max_value = current_max;

  return {node_set, weights};
}

vector<pair<Var, ExpressionImpl>> read_left_vars(const Node& node, const string& var_id = "")
{
  const auto& l_nodes = node.lhs;

  assert(l_nodes.size() > 0);

  vector<pair<Var, ExpressionImpl>> exps;
  for (const auto& l_node : l_nodes) {
    if (not var_id.empty() and l_node.id != var_id) {
      continue;
    }

    exps.push_back({l_node, get_var_expression(l_node)});
  }

  return exps;
}

/// This function creates a map to connect to different variables
/// @param pre_image  Subset of the domain of the expression we want to connect
/// @param edge_domain  Domain of the map
/// @param var_exp  Original expression of the variable
/// @param set_offset  Offset of the node, only applied to the first dimension
/// @param dimension_offsets  Offset shared by all nodes for the rest of dimensions
/// The map goes to the elements of the variable array (var_exps applied to pre_image), which is
/// where create_set_of_nodes places each node.
/// NOTE: it assumes var_exps has slope 0 or 1 in each dimension and that it is the expression of
/// the node's first left hand side variable (true for every current input).
Map create_set_edge_map(const Set& pre_image, const Set& edge_domain, const ExpressionImpl& var_exps, int set_offset,
                        const vector<int>& dimension_offsets)
{
  SBG::LIB::Map map;

  ExpressionImpl map_exps;
  int i = 0;
  for (const auto& var_exp : var_exps) {
    // If the slope is 0, we just return the expression.
    if (var_exp.slope() == 0) {
      logging::sbg_log << "Creating constant interval" << endl;
      Int offset = var_exp.offset().numerator();
      offset += (i == 0) ? set_offset : dimension_offsets[i];

      LinearExpr map_exp(var_exp.slope(), offset);
      map_exps.push_back(map_exp);
      i++;

      continue;
    }

    // We start from the original offset and substract the domain offset
    Int offset = var_exp.offset().numerator();
    offset += (i == 0) ? set_offset : dimension_offsets[i];

    offset = offset - edge_domain.minElem()[i];

    // Then we take the minimum element of the pre-image and add the offset
    Int min_elem = pre_image.minElem()[i];
    offset += min_elem;

    // We set the offset
    LinearExpr map_exp = LinearExpr(var_exp.slope(), Rational(offset, 1));

    map_exps.push_back(map_exp);

    i++;
  }
  logging::sbg_log << "created " << i << " maps out of " << to_expression(var_exps) << endl;

  map = Map(edge_domain, to_expression(map_exps));

  return map;
}

/// Creates the domain of a set-edge for a piece of the image intersection. As with nodes, the first
/// dimension starts at max_value, and the other ones are the piece's shifted by dimension_offsets.
Set get_edge_domain(const MultiDimInter& image_intersection_piece, const vector<int>& dimension_offsets, int& max_value)
{
  SetAccessKey key = SetAccess::key();

  const Interval& first_interval = image_intersection_piece[0];
  MultiDimInter edge_domain(Interval(max_value, 1, max_value + first_interval.cardinal() - 1));
  max_value += first_interval.cardinal();

  for (size_t i = 1; i < image_intersection_piece.arity(); i++) {
    const Interval& interval = image_intersection_piece[i];
    edge_domain.emplaceBack(Interval(interval.begin() + dimension_offsets[i], interval.step(), interval.end() + dimension_offsets[i]));
  }

  logging::sbg_log << "get_edge_domain " << image_intersection_piece << " -> " << edge_domain << endl;

  return key.createSet(OrderedSet(edge_domain));
}

tuple<Set, PWMap, PWMap, EdgeCost> create_graph_edges(const std::map<int, Node>& nodes, const map<int, int>& node_offsets,
                                                      const vector<int>& dimension_offsets, int& max_value, bool compact_maps)
{
  SetAccessKey key = SetAccess::key();
  Set edge_set;              // Our set of edges
  PWMap rhs_maps = PWMap();  // Map object of one of the sides
  PWMap lhs_maps = PWMap();  // Map object of one of the other side
  EdgeCost costs;            // Weight of edges

  for (const auto& [id, node] : nodes) {
    logging::sbg_log << "Looking for connections with " << id << endl;

    // Define the equation intervals (without offsets)
    MultiDimInter interval_set_piece;
    for (const auto& node_interval : node.intervals) {
      Interval interval(node_interval.first, 1, node_interval.second);
      interval_set_piece.emplaceBack(interval);
    }
    Set current_node_domain = key.createSet(OrderedSet(interval_set_piece));

    vector<pair<Var, ExpressionImpl>> this_node_exps = read_left_vars(node);

    // Now, iterate the right hand side expresions to connect them to their definitions.
    for (const Var& right_var : node.rhs) {
      ExpressionImpl right_exps;
      for (const auto& exp_values : right_var.exps) {
        LinearExpr right_exp = LinearExpr(Rational(exp_values.first, 1), Rational(exp_values.second, 1));
        right_exps.push_back(right_exp);
      }

      // Now, calculate the image of the rhs expression
      auto rhs_map = Map(current_node_domain, to_expression(right_exps));
      // This is the image *used* by this expression, wwe want to
      // check where is defined.
      auto used_node_image = rhs_map.image();

      // Definitions of this variable are on defs field. We want to check if
      // intersects with any node
      for (int i : right_var.defs) {
        logging::sbg_log << "Is it connected to " << i << "?" << endl;
        auto node_candidate = nodes.at(i);

        // Domain of the node candidate
        Set node_candidate_domain = get_node_domain<Set>(node_candidate);

        // look for definitions of the same variable
        auto exps_and_var_names = read_left_vars(node_candidate, right_var.id);
        for (const auto& [var, node_candidate_exps] : exps_and_var_names) {
          if (var.id != right_var.id) {
            continue;
          }

          // Now, get the image.
          auto node_candidate_map = Map(node_candidate_domain, to_expression(node_candidate_exps));
          auto node_candidate_image = node_candidate_map.image();

          // we want to see if the intersection of the images is not empty
          auto candidate_image_intersection = node_candidate_image.intersection(used_node_image);
          if (candidate_image_intersection.isEmpty()) {
            logging::sbg_log << "No, it is not" << endl;
            continue;
          }
          logging::sbg_log << "Yes, it is: " << candidate_image_intersection << endl;

          // Now we need to create both maps, let's create their domain.
          // we need to create an edge for each left hand side variable, that means a couple of maps for each one
          const auto& [_, exp] = *this_node_exps.begin();

          auto first_lhs_node_candidate = get_var_expression(node_candidate.lhs[0]);

          // Each piece of the intersection is a box, so it gets its own set-edge and maps.
          for (const MultiDimInter& piece : key.pieces(get<OrderedSet>(key.impl(candidate_image_intersection)))) {
            Set intersection_piece = key.createSet(OrderedSet(piece));

            int max_value_copy = max_value;
            Set edge_domain_set = get_edge_domain(piece, dimension_offsets, max_value_copy);

            // Create map to node candidate
            auto pre_image_candidate = node_candidate_map.preImage(intersection_piece);
            auto new_node_candidate_map =
                create_set_edge_map(pre_image_candidate, edge_domain_set, first_lhs_node_candidate, node_offsets.at(i), dimension_offsets);
            logging::sbg_log << "map is " << new_node_candidate_map << endl;
            logging::sbg_log << "image: " << new_node_candidate_map.image() << endl;

            // Create map to current node
            auto pre_image_current_node = rhs_map.preImage(intersection_piece);
            auto current_node_map =
                create_set_edge_map(pre_image_current_node, edge_domain_set, exp, node_offsets.at(id), dimension_offsets);
            logging::sbg_log << "map is " << current_node_map << endl;
            logging::sbg_log << "image: " << current_node_map.image() << endl;

            if (not(current_node_map.image() == new_node_candidate_map.image())) {
              lhs_maps.insert(current_node_map);
              rhs_maps.insert(new_node_candidate_map);
              edge_set = edge_set.cup(edge_domain_set);
              max_value = max_value_copy;
              // Cost 1 is the default value, there is no need to store it
              if (var.cost != 1) {
                costs.insert({edge_domain_set, var.cost});
              }
            } else {
              logging::sbg_log << "ignoring it since it's a reflexive conexion" << endl;
            }
            logging::sbg_log << "----" << endl;
          }
        }
      }
    }
  }

  if (compact_maps) {
    rhs_maps.compact();
    lhs_maps.compact();
  }

  return {edge_set, rhs_maps, lhs_maps, costs};
}

/// @brief  Add documentation
/// @param nodes
/// @return
SBG::LIB::WeightedSBGraph create_sb_graph(const std::map<int, Node>& nodes, bool compact_maps)
{
  int max_value = 0;              // We track the max value, so we avoid domain collision between edges and nodes
  map<int, int> node_offsets;     // First dimension offset of each node
  vector<int> dimension_offsets;  // Offset of the rest of dimensions, shared by all nodes

  // Now, we create our set of nodes.
  auto [node_set, weights] = create_set_of_nodes(nodes, node_offsets, dimension_offsets, max_value);
  logging::sbg_log << "node_set " << node_set << endl;

  // Create edges and maps.
  auto [edge_set, left_maps, right_maps, costs] = create_graph_edges(nodes, node_offsets, dimension_offsets, max_value, compact_maps);

  // Now, let's create a graph
  SBG::LIB::WeightedSBGraph graph(node_set, PWMap(), left_maps, right_maps, PWMap());  // This will be our graph
  graph.set_node_weights(weights);
  graph.set_edge_costs(costs);

  return graph;
}

size_t add_adjacent_nodes(const Map& incoming_map, const Map& arrival_map, const Set& node, Set& adjacents)
{
  auto map_image = incoming_map.domain();
  auto node_map_intersection = map_image.intersection(node);

  size_t qty = 0;
  if (not node_map_intersection.isEmpty()) {
    auto pre_image = incoming_map.preImage(node_map_intersection);
    auto adjs = arrival_map.image(pre_image);
    qty += get_node_size(adjs, NodeWeight());
    adjacents = adjacents.cup(adjs);
  }

  return qty;
}

/// @brief Splits the dimensions [dim, arity) of a set piece into its first n elements (in lexicographic
/// order) and the remaining ones. It requires 0 < n < cardinal of those dimensions.
/// @return a pair with the pieces of the taken elements and the pieces of the remaining ones.
pair<vector<MultiDimInter>, vector<MultiDimInter>> split_first_elements(const MultiDimInter& piece, size_t dim, size_t n)
{
  const Interval& head = piece[dim];
  const Int step = head.step();

  size_t inner = 1;
  for (size_t d = dim + 1; d < piece.arity(); d++) {
    inner *= piece[d].cardinal();
  }

  // Builds [begin:step:end] x sub, or [begin:step:end] x piece[dim + 1 ..] when there is no sub.
  auto make_piece = [&](Int begin, Int end, const MultiDimInter* sub) {
    MultiDimInter result(Interval(begin, step, end));
    if (sub) {
      for (const Interval& i : *sub) {
        result.emplaceBack(i);
      }
    } else {
      for (size_t d = dim + 1; d < piece.arity(); d++) {
        result.emplaceBack(piece[d]);
      }
    }
    return result;
  };

  const size_t full = n / inner;
  const size_t rest = n % inner;
  const Int row = head.begin() + Int(full) * step;

  vector<MultiDimInter> taken, remaining;
  if (full > 0) {
    taken.push_back(make_piece(head.begin(), row - step, nullptr));
  }

  Int next_row = row;
  if (rest > 0) {
    auto [sub_taken, sub_remaining] = split_first_elements(piece, dim + 1, rest);
    for (const auto& sub : sub_taken) {
      taken.push_back(make_piece(row, row, &sub));
    }
    for (const auto& sub : sub_remaining) {
      remaining.push_back(make_piece(row, row, &sub));
    }
    next_row += step;
  }

  if (next_row <= head.end()) {
    remaining.push_back(make_piece(next_row, head.end(), nullptr));
  }

  return make_pair(taken, remaining);
}

}  // namespace

pair<MultiDimInter, MultiDimInter> cut_interval(const MultiDimInter& interval, int cut_value)
{
  int interval_begin = interval[0].begin();
  int interval_end = interval[0].end();
  Interval interval_1(interval_begin, 1, cut_value);
  Interval interval_2(cut_value + 1, 1, interval_end);

  MultiDimInter set_1;
  set_1.emplaceBack(interval_1);

  MultiDimInter set_2;
  set_2.emplaceBack(interval_2);

  return make_pair(set_1, set_2);
}

size_t get_set_size(const Set& set)
{
  SetAccessKey key = SetAccess::key();
  size_t size = 0;

  for (auto s : key.pieces(get<OrderedSet>(key.impl(set)))) {
    for (size_t i = 0; i < s.arity(); i++) {
      auto sp = s[i];
      size += sp.end() - sp.begin() + 1;
    }
  }

  return size;
}

Set to_set(const MultiDimInter& piece) { return SetAccess::key().createSet(OrderedSet(piece)); }

SBG::LIB::WeightedSBGraph build_sb_graph(const string& filename, bool compact_maps)
{
  logging::sbg_log << "Reading " << filename << "..." << endl;

  // Parse json document
  Document document;
  ifstream ifs(filename);
  IStreamWrapper isw(ifs);
  document.ParseStream(isw);

  // Now read the document and convert it into a known type
  auto nodes = create_node_objects_from_json(document);

  // Now, let's get our graph
  auto graph = create_sb_graph(nodes, compact_maps);

  SBG_LOG << graph;

  return graph;
}

Set get_adjacents(const SBG::LIB::SBG& graph, const Set& node)
{
  Set adjacents;

  // Fill adjacents
  unsigned acc = 0;
  PWMap pw_map1 = graph.map1();
  PWMap pw_map2 = graph.map2();
  for (auto it1 = pw_map1.begin(), it2 = pw_map2.begin(); it1 != pw_map1.end() and it2 != pw_map2.end(); ++it1, ++it2) {
    const Map& map1 = *it1;
    const Map& map2 = *it2;

    acc += add_adjacent_nodes(map1, map2, node, adjacents);

    auto map2_minus_map1_dom = map2.domain().difference(map1.domain());
    if (not map2_minus_map1_dom.isEmpty()) {
      Map map2_ = Map(map2_minus_map1_dom, map2.law());

      acc += add_adjacent_nodes(map2_, map1, node, adjacents);
    }
  }

  return adjacents;
}

pair<Set, Set> cut_interval_by_dimension(const Set& set_piece, const NodeWeight& node_weight, std::size_t size)
{
  SetAccessKey key = SetAccess::key();
  if (set_piece.isEmpty()) {
    return make_pair(Set(), Set());
  }

  if (size == 0) {
    return make_pair(Set(), set_piece);
  }

  // OrderedSet pieces are already sorted by minElem(), so we can walk them in lexicographic order.
  OrderedSet::OrdMDICollection taken, remaining;
  for (const MultiDimInter& piece : key.pieces(get<OrderedSet>(key.impl(set_piece)))) {
    if (size == 0) {
      remaining.push_back(piece);
      continue;
    }

    const size_t cost = unsigned(get_set_cost(piece, node_weight));
    const size_t available = piece.cardinal();
    const size_t n = min(available, size / cost);

    if (n == 0) {
      remaining.push_back(piece);
      continue;
    }

    if (n == available) {
      taken.push_back(piece);
    } else {
      auto [sub_taken, sub_remaining] = split_first_elements(piece, 0, n);
      taken.insert(taken.end(), sub_taken.begin(), sub_taken.end());
      remaining.insert(remaining.end(), sub_remaining.begin(), sub_remaining.end());
    }

    size -= n * cost;
  }

  // OrderedSet::cup expects its pieces sorted by minElem(). Pieces are disjoint by construction,
  // but with multi-piece inputs a partial-row remainder can sort after a later untouched piece.
  auto by_min_elem = [](const MultiDimInter& a, const MultiDimInter& b) { return a.minElem() < b.minElem(); };
  std::sort(taken.begin(), taken.end(), by_min_elem);
  std::sort(remaining.begin(), remaining.end(), by_min_elem);

  return make_pair(key.createSet(OrderedSet(std::move(taken))), key.createSet(OrderedSet(std::move(remaining))));
}

size_t get_node_size(const MultiDimInter& node, const NodeWeight& node_weight)
{
  int weight = get_set_cost(node, node_weight);

  size_t acc = node.cardinal();
  acc *= weight;

  return acc;
}

size_t get_node_size(const Set& node, const NodeWeight& node_weight)
{
  SetAccessKey key = SetAccess::key();
  if (node.isEmpty()) {
    return 0;
  }

  size_t size = 0;
  for (const auto& set_piece : key.pieces(get<OrderedSet>(key.impl(node)))) {
    size += get_node_size(set_piece, node_weight);
  }

  return size;
}

size_t get_partition_size(const vector<Set>& node, const NodeWeight& node_weight)
{
  size_t size = 0;
  for (const auto& set_piece : node) {
    size += get_node_size(set_piece, node_weight);
  }

  return size;
}

unsigned get_edge_set_cost(const MultiDimInter& edges, const EdgeCost& edge_cost)
{
  if (edges.isEmpty()) {
    return 0;
  }

  // Edges with cost 1 are not stored, so each edge counts 1 plus the extra cost of the stored ones it
  // belongs to. It works even if the piece spans edge sets with different costs.
  const Set edges_set = to_set(edges);
  unsigned acc = edges.cardinal();
  for (const auto& [cost_set, cost] : edge_cost) {
    acc += edges_set.intersection(cost_set).cardinal() * (cost - 1);
  }

  return acc;
}

unsigned get_edge_set_cost(const SBG::LIB::Set& edges, const EdgeCost& edge_cost)
{
  SetAccessKey key = SetAccess::key();
  if (edges.isEmpty()) {
    return 0;
  }

  unsigned size = 0;
  for (const auto& set_piece : key.pieces(get<OrderedSet>(key.impl(edges)))) {
    size += get_edge_set_cost(set_piece, edge_cost);
  }

  return size;
}

void flatten_set(Set& set, const WeightedSBGraph& graph)
{
  SetAccessKey key = SetAccess::key();
  if ((not set.isEmpty()) and set.arity() > 1) {
    logging::sbg_log << "flatten_set for sets with " << set.arity() << " is not implemented" << endl;
    return;
  }

  auto canonize = [](vector<MultiDimInter>& set_vector) {
    if (set_vector.empty()) {
      return set_vector;
    }

    sort_partition_intervals(set_vector);
    vector<MultiDimInter> new_set_vector = {*set_vector.begin()};
    for (size_t new_set_vector_idx = 0, set_vector_idx = 1; set_vector_idx < set_vector.size(); set_vector_idx++) {
      if (new_set_vector[new_set_vector_idx][0].end() + 1 == set_vector[set_vector_idx][0].begin()) {
        new_set_vector[new_set_vector_idx] =
            Interval(new_set_vector[new_set_vector_idx][0].begin(), 1, set_vector[set_vector_idx][0].end());
      } else {
        new_set_vector.emplace_back(set_vector[set_vector_idx]);
        new_set_vector_idx++;
      }
    }

    return new_set_vector;
  };

  Set new_partition;
  for (const auto& v : key.pieces(get<OrderedSet>(key.impl(graph.V())))) {
    vector<MultiDimInter> set_piece_this_node_vector;
    for (auto set_piece : key.pieces(get<OrderedSet>(key.impl(set)))) {
      if (not v.intersection(set_piece).isEmpty()) {
        set_piece_this_node_vector.emplace_back(set_piece);
      }
    }

    set_piece_this_node_vector = canonize(set_piece_this_node_vector);
    vector<Set> set_this_vector_nodes;
    for_each(set_piece_this_node_vector.begin(), set_piece_this_node_vector.end(),
             [&set_this_vector_nodes, &key](const auto& sp) { set_this_vector_nodes.push_back(key.createSet(OrderedSet(sp))); });
    new_partition = new_partition.cup(from_vector(set_this_vector_nodes));
  }

  auto diff = set.difference(new_partition);
  assert(diff.isEmpty());

  set = new_partition;
}

SBG::LIB::WeightedSBGraph create_air_conditioners_graph()
{
  Set nodes;
  nodes = nodes.cup(Set(0, 1, 99));     // th
  nodes = nodes.cup(Set(100, 1, 100));  // ierr
  nodes = nodes.cup(Set(101, 1, 101));  // ptotal
  nodes = nodes.cup(Set(102, 1, 103));  // ev_1
  nodes = nodes.cup(Set(104, 1, 105));  // ev_2
  nodes = nodes.cup(Set(106, 1, 106));  // ev_3
  nodes = nodes.cup(Set(107, 1, 107));  // ev_4
  nodes = nodes.cup(Set(108, 1, 108));  // ev_5
  nodes = nodes.cup(Set(109, 1, 158));  // ev_6
  nodes = nodes.cup(Set(159, 1, 208));  // ev_7
  nodes = nodes.cup(Set(209, 1, 308));  // ev_8

  // maps
  PWMap lhs_maps = PWMap();
  PWMap rhs_maps = PWMap();

  lhs_maps.insert(Map(Set(319, 1, 368), Expression(Rational(1), Rational(-319, 1))));  // E1
  rhs_maps.insert(Map(Set(319, 1, 368), Expression(Rational(1), Rational(-210, 1))));

  lhs_maps.insert(Map(Set(369, 1, 418), Expression(Rational(1), Rational(-319, 1))));  // E2
  rhs_maps.insert(Map(Set(369, 1, 418), Expression(Rational(1), Rational(-210, 1))));

  lhs_maps.insert(Map(Set(419, 1, 518), Expression(Rational(1), Rational(-419, 1))));  // E3
  rhs_maps.insert(Map(Set(419, 1, 518), Expression(Rational(1), Rational(-210, 1))));

  lhs_maps.insert(Map(Set(519, 1, 519), Expression(Rational(0), 100)));  // E4
  rhs_maps.insert(Map(Set(519, 1, 519), Expression(Rational(0), 106)));

  lhs_maps.insert(Map(Set(520, 1, 520), Expression(Rational(0), 100)));  // E5
  rhs_maps.insert(Map(Set(520, 1, 520), Expression(Rational(0), 107)));

  lhs_maps.insert(Map(Set(521, 1, 521), Expression(Rational(0), 100)));  // E6
  rhs_maps.insert(Map(Set(521, 1, 521), Expression(Rational(0), 108)));

  lhs_maps.insert(Map(Set(522, 1, 523), Expression(Rational(1), Rational(-420, 1))));  // E7
  rhs_maps.insert(Map(Set(522, 1, 523), Expression(Rational(1), Rational(-418, 1))));

  lhs_maps.insert(Map(Set(524, 1, 525), Expression(Rational(1), Rational(-420, 1))));  // E8
  rhs_maps.insert(Map(Set(524, 1, 525), Expression(Rational(0), 101)));

  lhs_maps.insert(Map(Set(526, 1, 526), Expression(Rational(0), 106)));  // E9
  rhs_maps.insert(Map(Set(526, 1, 526), Expression(Rational(0), 108)));

  lhs_maps.insert(Map(Set(527, 1, 527), Expression(Rational(0), 107)));  // E10
  rhs_maps.insert(Map(Set(527, 1, 527), Expression(Rational(0), 108)));

  lhs_maps.insert(Map(Set(528, 1, 528), Expression(Rational(0), 101)));  // E11
  rhs_maps.insert(Map(Set(528, 1, 528), Expression(Rational(0), 108)));

  lhs_maps.insert(Map(Set(529, 1, 578), Expression(Rational(0), 102)));  // E12
  rhs_maps.insert(Map(Set(529, 1, 578), Expression(Rational(1), Rational(-420, 1))));

  lhs_maps.insert(Map(Set(579, 1, 628), Expression(Rational(0), 103)));  // E13
  rhs_maps.insert(Map(Set(579, 1, 628), Expression(Rational(1), Rational(-420, 1))));

  lhs_maps.insert(Map(Set(629, 1, 678), Expression(Rational(0), 108)));  // E14
  rhs_maps.insert(Map(Set(629, 1, 678), Expression(Rational(1), Rational(-520, 1))));

  lhs_maps.insert(Map(Set(679, 1, 729), Expression(Rational(0), 108)));  // E15
  rhs_maps.insert(Map(Set(679, 1, 729), Expression(Rational(1), Rational(-520, 1))));

  auto vmap = PWMap();
  auto emap = PWMap();

  // Now, let's build a graph!
  SBG::LIB::WeightedSBGraph graph(nodes, vmap, rhs_maps, lhs_maps, emap);  // This will be our graph

  return graph;
}

WeightedSBGraph create_air_conditioners_with_controller_graph(int size, int sections, bool duplicate_1_n_conns)
{
  SetAccessKey key = SetAccess::key();
  int quarter = size / sections;
  int start_q = (2 * size) + 13;

  Set nodes;

  // th [label="N1=th {0:999}"]
  auto th = Interval(0, 1, size - 1);
  nodes = nodes.cup(key.createSet(OrderedSet(th)));
  int current_offset = size;

  // ierr [label="N2=ierr{1000:1000}"]
  int ierr_domain_init = current_offset;
  auto ierr = Interval(current_offset, 1, current_offset);
  nodes = nodes.cup(key.createSet(OrderedSet(ierr)));
  current_offset += 1;

  // ptotal [label="N3=ptotal {1001:1001}"]
  int ptotal_domain_init = current_offset;
  auto ptotal = Interval(current_offset, 1, current_offset);
  nodes = nodes.cup(key.createSet(OrderedSet(ptotal)));
  current_offset += 1;

  // ev_1 [label="N4=ev_1 {1002:1005}"
  int ev_1_domain_init = current_offset;
  auto ev_1 = Interval(current_offset, 1, current_offset + sections - 1);
  nodes = nodes.cup(key.createSet(OrderedSet(ev_1)));
  current_offset += sections;

  // ev_2 [label="N5=ev_2 {1006:1009}"]
  int ev_2_domain_init = current_offset;
  auto ev_2 = Interval(current_offset, 1, current_offset + sections - 1);
  nodes = nodes.cup(key.createSet(OrderedSet(ev_2)));
  current_offset += sections;

  // ev_3 [label="N6=ev_3 {1010:1010}"]
  int ev_3_domain_init = current_offset;
  auto ev_3 = Interval(current_offset, 1, current_offset);
  nodes = nodes.cup(key.createSet(OrderedSet(ev_3)));
  current_offset += 1;

  // ev_4 [label="N7=ev_4 {1011:1011}"]
  int ev_4_domain_init = current_offset;
  auto ev_4 = Interval(current_offset, 1, current_offset);
  nodes = nodes.cup(key.createSet(OrderedSet(ev_4)));
  current_offset += 1;

  // ev_5 [label="N8=ev_5 {1012:1012}"]
  int ev_5_domain_init = current_offset;
  auto ev_5 = Interval(current_offset, 1, current_offset);
  nodes = nodes.cup(key.createSet(OrderedSet(ev_5)));
  current_offset += 1;

  // ev_6 [label="N9=ev_6 {1013:2012}"]
  int ev_6_domain_init = current_offset;
  auto ev_6 = Interval(current_offset, 1, current_offset + (size - 1));
  nodes = nodes.cup(key.createSet(OrderedSet(ev_6)));
  current_offset += size;

  // nodes from 10 to 13 in the example with 4 sections
  // ev_7 [label="N10=ev_7 {2013:2262}"]
  // ev_8 [label="N11=ev_8 {2263:2512}"]
  // ev_9 [label="N12=ev_9 {2513:2762}"]
  int part_total_domain_init = current_offset;
  for (int i = 0; i < sections; i++) {
    auto ev_i = Interval(current_offset, 1, current_offset + quarter - 1);
    nodes = nodes.cup(key.createSet(OrderedSet(ev_i)));
    current_offset += quarter;
  }

  // maps
  PWMap rhs_maps = PWMap();
  PWMap lhs_maps = PWMap();

  // th -> ev_6 [label="<- {3013:4012} -> ", arrowhead="none"]
  rhs_maps.insert(Map(Set(current_offset, 1, current_offset + (size - 1)), Expression(Rational(1), Rational(-current_offset, 1))));
  lhs_maps.insert(
      Map(Set(current_offset, 1, current_offset + (size - 1)), Expression(Rational(1), Rational(ev_6_domain_init - current_offset, 1))));
  current_offset += size;

  if (duplicate_1_n_conns) {
    rhs_maps.insert(Map(Set(current_offset, 1, current_offset + (size - 1)), Expression(Rational(1), Rational(-current_offset, 1))));
    lhs_maps.insert(
        Map(Set(current_offset, 1, current_offset + (size - 1)), Expression(Rational(1), Rational(ev_6_domain_init - current_offset, 1))));
    current_offset += size;
  }

  // th -> ev_7 [label="<- {4013:4262} -> ", arrowhead="none"]
  // th -> ev_8 [label="<- {4263:4512} -> ", arrowhead="none"]
  // th -> ev_9 [label="<- {4513:4762} -> ", arrowhead="none"]
  // th -> ev_10 [label="<- {4763:5012} -> ", arrowhead="none"]
  for (int i = 0; i < sections; i++) {
    rhs_maps.insert(
        Map(Set(current_offset, 1, current_offset + (quarter - 1)), Expression(Rational(1), Rational(-current_offset + i * quarter, 1))));
    lhs_maps.insert(Map(Set(current_offset, 1, current_offset + (quarter - 1)),
                        Expression(Rational(1), Rational(part_total_domain_init + i * quarter - current_offset, 1))));
    current_offset += quarter;
  }
  if (duplicate_1_n_conns) {
    for (int i = 0; i < sections; i++) {
      rhs_maps.insert(
          Map(Set(current_offset, 1, current_offset + (quarter - 1)), Expression(Rational(1), Rational(-current_offset + i * quarter, 1))));
      lhs_maps.insert(Map(Set(current_offset, 1, current_offset + (quarter - 1)),
                          Expression(Rational(1), Rational(part_total_domain_init + i * quarter - current_offset, 1))));
      current_offset += quarter;
    }
  }

  // ierr -> ev_3 [label="<- {5013:5013} -> ", arrowhead="none"]
  rhs_maps.insert(Map(Set(current_offset, 1, current_offset), Expression(Rational(0), ierr_domain_init)));
  lhs_maps.insert(Map(Set(current_offset, 1, current_offset), Expression(Rational(0), ev_3_domain_init)));
  current_offset += 1;

  // ierr -> ev_4 [label="<- {5014:5014} -> ", arrowhead="none"]
  rhs_maps.insert(Map(Set(current_offset, 1, current_offset), Expression(Rational(0), ierr_domain_init)));
  lhs_maps.insert(Map(Set(current_offset, 1, current_offset), Expression(Rational(0), ev_4_domain_init)));
  current_offset += 1;

  // ierr -> ev_5 [label="<- {5015:5015} -> ", arrowhead="none"]
  rhs_maps.insert(Map(Set(current_offset, 1, current_offset), Expression(Rational(0), ierr_domain_init)));
  lhs_maps.insert(Map(Set(current_offset, 1, current_offset), Expression(Rational(0), ev_5_domain_init)));
  current_offset += 1;

  // ptotal -> ev_1 [label="1001 <- {5016:5019} -> ", arrowhead="none"]
  rhs_maps.insert(Map(Set(current_offset, 1, current_offset + sections - 1), Expression(Rational(0), ptotal_domain_init)));
  lhs_maps.insert(
      Map(Set(current_offset, 1, current_offset + sections - 1), Expression(Rational(1), Rational(ev_1_domain_init - current_offset, 1))));
  current_offset += sections;

  // ptotal -> ev_2 [label="1001 <- {5020:5023} -> ", arrowhead="none"]
  rhs_maps.insert(Map(Set(current_offset, 1, current_offset + sections - 1), Expression(Rational(0), ptotal_domain_init)));
  lhs_maps.insert(
      Map(Set(current_offset, 1, current_offset + sections - 1), Expression(Rational(1), Rational(ev_2_domain_init - current_offset, 1))));
  current_offset += sections;

  // ptotal -> ev_5 [label="1001 <- {5024:5024} -> 1012", arrowhead="none"]
  rhs_maps.insert(Map(Set(current_offset, 1, current_offset), Expression(Rational(0), ptotal_domain_init)));
  lhs_maps.insert(Map(Set(current_offset, 1, current_offset), Expression(Rational(0), ev_5_domain_init)));
  current_offset += 1;

  // ev_1 -> ev_2 [label=" <- {5025:5028} -> ", arrowhead="none"]
  rhs_maps.insert(
      Map(Set(current_offset, 1, current_offset + sections - 1), Expression(Rational(1), Rational(ev_1_domain_init - current_offset, 1))));
  lhs_maps.insert(
      Map(Set(current_offset, 1, current_offset + sections - 1), Expression(Rational(1), Rational(ev_2_domain_init - current_offset, 1))));
  current_offset += sections;

  // ev_1 -> ev_7 [label="1002 <- {5029:5278} -> ", arrowhead="none"]
  // ev_1 -> ev_8 [label="1003 <- {5279:5528} -> ", arrowhead="none"]
  // ev_1 -> ev_9 [label="1004 <- {5529:5778} -> ", arrowhead="none"]
  // ev_1 -> ev_10 [label="1005 <- {5779:6028} -> ", arrowhead="none"]
  for (int i = 0; i < sections; i++) {
    rhs_maps.insert(Map(Set(current_offset, 1, current_offset + quarter - 1), Expression(Rational(0), ev_1_domain_init)));
    lhs_maps.insert(Map(Set(current_offset, 1, current_offset + quarter - 1),
                        Expression(Rational(1), Rational(part_total_domain_init - current_offset + quarter * i, 1))));
    current_offset += quarter;
  }
  if (duplicate_1_n_conns) {
    for (int i = 0; i < sections; i++) {
      rhs_maps.insert(Map(Set(current_offset, 1, current_offset + quarter - 1), Expression(Rational(0), ev_1_domain_init)));
      lhs_maps.insert(Map(Set(current_offset, 1, current_offset + quarter - 1),
                          Expression(Rational(1), Rational(part_total_domain_init - current_offset + quarter * i, 1))));
      current_offset += quarter;
    }
  }

  // ev_3 -> ev_5 [label="1010 <- {6029:6029} -> 1012", arrowhead="none"]
  rhs_maps.insert(Map(Set(current_offset, 1, current_offset), Expression(Rational(0), ev_3_domain_init)));
  lhs_maps.insert(Map(Set(current_offset, 1, current_offset), Expression(Rational(0), ev_5_domain_init)));
  current_offset += 1;

  // ev_4 -> ev_5 [label="1011 <- {6030:6030} -> 1012", arrowhead="none"]
  rhs_maps.insert(Map(Set(current_offset, 1, current_offset), Expression(Rational(0), ev_4_domain_init)));
  lhs_maps.insert(Map(Set(current_offset, 1, current_offset), Expression(Rational(0), ev_5_domain_init)));
  current_offset += 1;

  // ev_5 -> ev_7 [label="1012 <- {6031:6280} -> ", arrowhead="none"]
  // ev_5 -> ev_8 [label="1012 <- {6281:6530} -> ", arrowhead="none"]
  // ev_5 -> ev_9 [label="1012 <- {6531:6780} -> ", arrowhead="none"]
  // ev_5 -> ev_10 [label="1012 <- {6781:7030} -> ", arrowhead="none"]
  for (int i = 0; i < sections; i++) {
    rhs_maps.insert(Map(Set(current_offset, 1, current_offset + quarter - 1), Expression(Rational(0), ev_5_domain_init)));
    lhs_maps.insert(Map(Set(current_offset, 1, current_offset + quarter - 1),
                        Expression(Rational(1), Rational(-current_offset + part_total_domain_init + i * quarter, 1))));
    current_offset += quarter;
  }

  auto vmap = PWMap();
  auto emap = PWMap();

  // Now, let's build a graph!
  SBG::LIB::WeightedSBGraph graph(nodes, vmap, lhs_maps, rhs_maps, emap);  // This will be our graph

  cout << graph << endl;

  return graph;
}

WeightedSBGraph create_advection2D_graph(int size)
{
  Set nodes;

  // Real u[N,N];
  nodes = nodes.cup(Set(0, 1, size - 1).cartesianProduct(Set(0, 1, size - 1)));
  int current_offset_1 = size;
  int current_offset_2 = size;

  // maps
  PWMap rhs_maps = PWMap();
  PWMap lhs_maps = PWMap();

  // Borders
  // for i in 2:N loop
  //   der(u[i,1])=-ax*u[i,1]/dx - ay*(u[i,1] - u[i-1,1])/dy + r*(u[i,1]^2-u[i,1]^3);
  // end for;
  rhs_maps.insert(Map(Set(current_offset_1, 1, current_offset_1 + size - 2).cartesianProduct(Set(current_offset_2, 1, current_offset_2)),
                      Expression(Rational(1), Rational(-current_offset_1 + 1, 1))
                          .cartesianProduct(Expression(Rational(0), 0))));  // row fixed in 1 (first one)
  lhs_maps.insert(Map(Set(current_offset_1, 1, current_offset_1 + size - 2).cartesianProduct(Set(current_offset_2, 1, current_offset_2)),
                      Expression(Rational(1), Rational(-current_offset_1, 1)).cartesianProduct(Expression(Rational(0), 0))));
  current_offset_1 += size - 1;
  current_offset_2 += 1;

  // Borders
  // for j in 2:N loop
  //   der(u[1,j])=-ax*(u[1,j] - u[1,j-1])/dx - ay*u[1,j]/dy + r*(u[1,j]^2-u[1,j]^3);
  // end for;
  rhs_maps.insert(Map(Set(current_offset_1, 1, current_offset_1).cartesianProduct(Set(current_offset_2, 1, current_offset_2 + size - 2)),
                      Expression(Rational(0), 0)
                          .cartesianProduct(Expression(Rational(1), Rational(-current_offset_2 + 1, 1)))));  // row fixed in 1 (first one)
  lhs_maps.insert(Map(Set(current_offset_1, 1, current_offset_1).cartesianProduct(Set(current_offset_2, 1, current_offset_2 + size - 2)),
                      Expression(Rational(0), 0).cartesianProduct(Expression(Rational(1), Rational(-current_offset_2, 1)))));
  current_offset_1 += 1;
  current_offset_2 += size - 1;

  // Rest of the grid.
  // for i in 2:N, j in 2:N loop
  // der(u[i, j]) -> u[i,j-1]
  rhs_maps.insert(
      Map(Set(current_offset_1, 1, current_offset_1 + size - 2).cartesianProduct(Set(current_offset_2, 1, current_offset_2 + size - 2)),
          Expression(Rational(1), Rational(-current_offset_1 + 1, 1))
              .cartesianProduct(Expression(Rational(1), Rational(-current_offset_2 + 1, 1)))));  // row fixed in 1 (first one)
  lhs_maps.insert(
      Map(Set(current_offset_1, 1, current_offset_1 + size - 2).cartesianProduct(Set(current_offset_2, 1, current_offset_2 + size - 2)),
          Expression(Rational(1), Rational(-current_offset_1 + 1, 1))
              .cartesianProduct(Expression(Rational(1), Rational(-current_offset_2, 1)))));
  current_offset_1 += size - 1;
  current_offset_2 += size - 1;
  // der(u[i, j]) -> u[i-1,j])
  rhs_maps.insert(
      Map(Set(current_offset_1, 1, current_offset_1 + size - 2).cartesianProduct(Set(current_offset_2, 1, current_offset_2 + size - 2)),
          Expression(Rational(1), Rational(-current_offset_1 + 1, 1))
              .cartesianProduct(Expression(Rational(1), Rational(-current_offset_2 + 1, 1)))));  // row fixed in 1 (first one)
  lhs_maps.insert(
      Map(Set(current_offset_1, 1, current_offset_1 + size - 2).cartesianProduct(Set(current_offset_2, 1, current_offset_2 + size - 2)),
          Expression(Rational(1), Rational(-current_offset_1, 1))
              .cartesianProduct(Expression(Rational(1), Rational(-current_offset_2 + 1, 1)))));
  current_offset_1 += size - 1;
  current_offset_2 += size - 1;

  auto vmap = PWMap();
  auto emap = PWMap();

  // Now, let's build a graph!
  SBG::LIB::WeightedSBGraph graph(nodes, vmap, rhs_maps, lhs_maps, emap);  // This will be our graph

  // cout << graph << endl;

  return graph;
}

WeightedSBGraph create_starpu_graph(int size)
{
  // Tiles A[N,N]
  Set nodes = Set(0, 1, size - 1).cartesianProduct(Set(0, 1, size - 1));
  int current_offset_1 = size;
  int current_offset_2 = size;

  // maps
  PWMap rhs_maps = PWMap();  // edge -> (X, Y), the dependent tile
  PWMap lhs_maps = PWMap();  // edge -> the tile (X, Y) depends on

  // dgetrf_nopiv on (k, k) affects the tiles of row k and column k after it:
  //   (k, Y) depends on (k, k), for Y in k+1:N-1
  //   (X, k) depends on (k, k), for X in k+1:N-1
  // Edge (current_offset_1 + X, current_offset_2 + Y) stands for tile (X, Y), so each
  // off-diagonal tile has one edge, and its pivot is (k, k) with k = min(X, Y).
  Set getrf_edges;
  for (int k = 0; k < size - 1; k++) {
    // row k, right of the diagonal
    Set domain =
        Set(current_offset_1 + k, 1, current_offset_1 + k).cartesianProduct(Set(current_offset_2 + k + 1, 1, current_offset_2 + size - 1));
    // column k, below the diagonal
    domain = domain.cup(
        Set(current_offset_1 + k + 1, 1, current_offset_1 + size - 1).cartesianProduct(Set(current_offset_2 + k, 1, current_offset_2 + k)));

    lhs_maps.insert(Map(domain, Expression(Rational(0), k).cartesianProduct(Expression(Rational(0), k))));  // -> (k, k)
    getrf_edges = getrf_edges.cup(domain);
  }
  // -> (X, Y): the edge grid translated back to the tile grid
  rhs_maps.insert(Map(
      getrf_edges,
      Expression(Rational(1), Rational(-current_offset_1, 1)).cartesianProduct(Expression(Rational(1), Rational(-current_offset_2, 1)))));
  current_offset_1 += size;
  current_offset_2 += size;

  // dtrsm on (X, k) and (k, Y) affects dgemm on (X, Y) at step k:
  //   (X, Y) depends on (X, k) and on (k, Y), for X, Y in k+1:N-1
  // Edge (current_offset_1 + X, current_offset_2 + Y) stands for tile (X, Y), and the
  // offsets move after each map so the edge domains don't overlap.
  for (int k = 0; k < size - 1; k++) {
    // (X, Y) -> (X, k), previous element in the same row
    Set domain = Set(current_offset_1 + k + 1, 1, current_offset_1 + size - 1)
                     .cartesianProduct(Set(current_offset_2 + k + 1, 1, current_offset_2 + size - 1));
    rhs_maps.insert(Map(
        domain,
        Expression(Rational(1), Rational(-current_offset_1, 1)).cartesianProduct(Expression(Rational(1), Rational(-current_offset_2, 1)))));
    lhs_maps.insert(Map(domain, Expression(Rational(1), Rational(-current_offset_1, 1)).cartesianProduct(Expression(Rational(0), k))));
    current_offset_1 += size;
    current_offset_2 += size;

    // (X, Y) -> (k, Y), previous element in the same column
    domain = Set(current_offset_1 + k + 1, 1, current_offset_1 + size - 1)
                 .cartesianProduct(Set(current_offset_2 + k + 1, 1, current_offset_2 + size - 1));
    rhs_maps.insert(Map(
        domain,
        Expression(Rational(1), Rational(-current_offset_1, 1)).cartesianProduct(Expression(Rational(1), Rational(-current_offset_2, 1)))));
    lhs_maps.insert(Map(domain, Expression(Rational(0), k).cartesianProduct(Expression(Rational(1), Rational(-current_offset_2, 1)))));
    current_offset_1 += size;
    current_offset_2 += size;
  }

  auto vmap = PWMap();
  auto emap = PWMap();

  rhs_maps.compact();
  lhs_maps.compact();

  // Now, let's build a graph!
  SBG::LIB::WeightedSBGraph graph(nodes, vmap, rhs_maps, lhs_maps, emap);  // This will be our graph

  return graph;
}

Set split_sets_according_to_relations(const WeightedSBGraph& sb_graph)
{
  set<int> endpoints = {};
  SetAccessKey key = SetAccess::key();
  PWMap pw_map1 = sb_graph.map1();
  PWMap pw_map2 = sb_graph.map2();
  for (auto it1 = pw_map1.begin(), it2 = pw_map2.begin(); it1 != pw_map1.end() and it2 != pw_map2.end(); ++it1, ++it2) {
    const Interval im1 = key.pieces(get<OrderedSet>(key.impl((*it1).image()))).front()[0];
    endpoints.insert(im1.begin());
    endpoints.insert(im1.end() + 1);

    const Interval im2 = key.pieces(get<OrderedSet>(key.impl((*it2).image()))).front()[0];
    endpoints.insert(im2.begin());
    endpoints.insert(im2.end() + 1);
  }

  auto vertices = Set();
  for (auto it = endpoints.begin();;) {
    int current = *it;
    ++it;
    if (it == endpoints.end()) {
      break;
    }
    vertices = vertices.cup(Set(current, 1, *it - 1));
  }

  return vertices;
}

}  // namespace sbg_partitioner
