// Copyright (c) 2026 Aleksandr Bocharov
// SPDX-License-Identifier: MIT
// 2026-12-16
// https://github.com/Aleksandr3Bocharov/refalab

//----------  file avl_identifiers.c  -----------
//    AVL-tree construction for identifier table
//-----------------------------------------------

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include <stdbool.h>
#include "refalab.h"
#include "avl_identifiers.h"
#include "compiler.h"

// The identifier table is a single AVL tree; its nodes are T_LABEL.
// Identifiers are ordered by strncmp of the common prefix and then by length.
static T_LABEL *root = NULL; // tree root

// Fatal error: no memory for the identifier table.
void error_no_memory_labels(void)
{
    printf("\nNo memory for identifier table\n");
    exit(1);
    return;
}

// Follows the chain of EQU aliases (kind 0300) to the label that really holds the definition.
T_LABEL *resolve_label_alias(T_LABEL *label)
{
    while ((label->mode & 0300) == 0300)
        label = label->info.infop;
    return label;
}

// Creates a label for a new identifier: undefined, of unknown type, with the first
// usage position recorded.
static T_LABEL *new_label(const char *identifier, uint8_t identifier_length, size_t identifier_cursor_number)
{
    T_LABEL *label = (T_LABEL *)calloc(1, sizeof(T_LABEL));
#if defined REFALAB_DEBUG
    fprintf(stderr, "calloc(clu): label=%p identifier_length=%" PRIu8 " type=%" PRIo8 "\n", (void *)label, label->identifier_length, label->type);
#endif
    if (label == NULL)
        error_no_memory_labels();
    label->left_label = NULL;
    label->right_label = NULL;
    label->balance = 0;
    label->mode = 0;
    label->type = 0;
    label->last_usage_list = &label->usage_list;
    label->usage_list.next = NULL;
    for (uint8_t i = 1; i <= 5; i++)
        label->usage_list.cursor_numbers[i] = 0;
    label->usage_list.cursor_numbers[0] = identifier_cursor_number;
    label->cursor_number_defined = 0;
    strncpy(label->identifier, identifier, identifier_length);
    label->identifier_length = identifier_length;
    return label;
}

// Finds the label of an identifier, or creates it, and records the position of this
// use in the usage list (a position equal to the previous one is not repeated).
// An alias is resolved to the label it stands for.
// A new node is inserted with the path to it kept in two stacks, then the balance
// features are corrected moving up; a single or a double rotation restores the balance.
T_LABEL *lookup_label(const char *identifier, uint8_t identifier_length, size_t identifier_cursor_number)
// identifier_length identifier length
{
    // Empty tree: the new label becomes the root.
    if (root == NULL)
    { // empty tree
        root = new_label(identifier, identifier_length, identifier_cursor_number);
        return root;
    }
    // tree is't empty,begin push.
    // remember path in stack
    // Descent: the stacks hold the visited nodes and the direction taken at each of them
    // (45 levels are enough for an AVL tree of any practical size).
    uint8_t current_tree_depth = 0; // current  tree depth
    T_LABEL *label = root;
    T_LABEL *child_label;
    uint8_t balance;
    // Stacks of the path from the root.
    T_LABEL *labels_stack[45]; // stack for tree work
    uint8_t balances_stack[45];
    while (true)
    { // search step
        do
        {
            if (strncmp(identifier, label->identifier, identifier_length < label->identifier_length ? identifier_length : label->identifier_length) == 0)
            {
                if (identifier_length == label->identifier_length)
                { // include usage number to list
                    T_USAGE_LIST *last_usage_list = label->last_usage_list;
                    uint8_t i = 5;
                    while (last_usage_list->cursor_numbers[i] == 0)
                        i--;
                    if (last_usage_list->cursor_numbers[i] != identifier_cursor_number)
                    {
                        // include number to list
                        if (last_usage_list->cursor_numbers[5] == 0)
                            // it's free field in current item
                            last_usage_list->cursor_numbers[i + 1] = identifier_cursor_number;
                        else
                        { // create new item
                            T_USAGE_LIST *new_usage_list = (T_USAGE_LIST *)calloc(1, sizeof(T_USAGE_LIST));
#if defined REFALAB_DEBUG
                            fprintf(stderr, "calloc(clu): new_usage_list=%p\n", (void *)new_usage_list);
#endif
                            if (new_usage_list == NULL)
                                error_no_memory_labels();
                            last_usage_list->next = new_usage_list;
                            label->last_usage_list = last_usage_list->next;
                            new_usage_list->next = NULL;
                            for (i = 0; i <= 5; i++)
                                new_usage_list->cursor_numbers[i] = 0;
                            new_usage_list->cursor_numbers[0] = identifier_cursor_number;
                        };
                    }
                    label = resolve_label_alias(label);
                    return label;
                }
                else
                {
                    if (identifier_length > label->identifier_length)
                        balance = 0100;
                    else
                        balance = 0200;
                    break;
                }
            }
            if (strncmp(identifier, label->identifier, identifier_length < label->identifier_length ? identifier_length : label->identifier_length) > 0)
                balance = 0100;
            else
                balance = 0200;
        } while (false);
        labels_stack[current_tree_depth] = label;
        balances_stack[current_tree_depth] = balance;
        current_tree_depth++;
        // step down in tree
        if (balance == 0100)
            child_label = label->right_label;
        else
            child_label = label->left_label;
        if (child_label != NULL)
        {
            label = child_label;
            continue;
        };
        break;
    }
    // Include the new node into the tree.
    // include new node to tree
    T_LABEL *search_label = new_label(identifier, identifier_length, identifier_cursor_number);
    child_label = search_label;
    if (balance == 0100)
        label->right_label = child_label;
    else
        label->left_label = child_label;
    // necessary node is new
    while (true)
    { // move up and correct
        // balance  features
        current_tree_depth--;
        label = labels_stack[current_tree_depth];
        balance = label->balance;
        if (balance == 0)
        {
            label->balance = balances_stack[current_tree_depth];
            if (current_tree_depth != 0)
                continue;
            return search_label;
        };
        break;
    }
    // in this point balance != 0
    if (balance != balances_stack[current_tree_depth])
    {
        label->balance = 0;
        return search_label;
    };
    // Rebalancing.
    // tree turn
    // if balance = 0100 -- left turn
    // if balance = 0200 -- right turn
    if (balance == 0100)
        child_label = label->right_label;
    else
        child_label = label->left_label;
    T_LABEL *upper_label;
    if (balance == child_label->balance)
    {
        if (balance == 0100)
        { // once turn
            label->right_label = child_label->left_label;
            child_label->left_label = label;
        }
        else
        {
            label->left_label = child_label->right_label;
            child_label->right_label = label;
        };
        child_label->balance = 0;
        label->balance = child_label->balance;
        upper_label = child_label;
    }
    else
    { // twos turn
        T_LABEL *grand_child_label;
        if (balance == 0100)
        {
            grand_child_label = child_label->left_label;
            label->right_label = grand_child_label->left_label;
            child_label->left_label = grand_child_label->right_label;
            grand_child_label->left_label = label;
            grand_child_label->right_label = child_label;
        }
        else
        {
            grand_child_label = child_label->right_label;
            label->left_label = grand_child_label->right_label;
            child_label->right_label = grand_child_label->left_label;
            grand_child_label->right_label = label;
            grand_child_label->left_label = child_label;
        };
        const uint8_t negative_grand_child_label_balance = ~grand_child_label->balance & 0300;
        if (grand_child_label->balance == 0)
        {
            label->balance = 0;
            child_label->balance = label->balance;
        }
        else if (negative_grand_child_label_balance == balance)
        {
            label->balance = 0;
            child_label->balance = negative_grand_child_label_balance;
        }
        else
        {
            child_label->balance = 0;
            label->balance = negative_grand_child_label_balance;
        };
        grand_child_label->balance = 0;
        upper_label = grand_child_label;
    }; // end of twos turn
    // correct upper reference
    if (current_tree_depth == 0)
        root = upper_label;
    else
    {
        current_tree_depth--;
        if (balances_stack[current_tree_depth] == 0100)
            labels_stack[current_tree_depth]->right_label = upper_label;
        else
            labels_stack[current_tree_depth]->left_label = upper_label;
    };
    return search_label;
}

// In-order traversal (recursive on the left subtree, iterative on the right one).
static void traverse_down_label(T_LABEL *label, void (*handler)(T_LABEL *))
{
    T_LABEL *traverse_label = label;
    do
    {
        if (traverse_label->left_label != NULL)
            traverse_down_label(traverse_label->left_label, handler);
        (*handler)(traverse_label);
        traverse_label = traverse_label->right_label;
    } while (traverse_label != NULL);
    return;
}

// Calls the handler for every label in ascending order of identifiers.
void through_labels(void (*handler)(T_LABEL *))
{
    if (root != NULL)
        traverse_down_label(root, handler);
    return;
}

// Releases the subtree with the usage lists of its labels.
static void kill_tree(T_LABEL *label)
{
    T_LABEL *traverse_label = label;
    do
    {
        T_LABEL *child_traverse_label = traverse_label->left_label;
        if (child_traverse_label != NULL)
            kill_tree(child_traverse_label);
        T_USAGE_LIST *usage_list = traverse_label->usage_list.next;
        while (usage_list != NULL)
        {
            T_USAGE_LIST *temp_usage_list = usage_list->next;
#if defined REFALAB_DEBUG
            fprintf(stderr, "free(kill_tree): usage_list=%p\n", (void *)usage_list);
#endif
            free(usage_list);
            usage_list = temp_usage_list;
        }
        child_traverse_label = traverse_label->right_label;
#if defined REFALAB_DEBUG
        fprintf(stderr, "free(kill_tree): traverse_label=%p\n", (void *)traverse_label);
#endif
        free(traverse_label);
        traverse_label = child_traverse_label;
    } while (traverse_label != NULL);
    return;
}

// Releases the whole identifier table.
void labels_terminate(void)
{
    if (root != NULL)
    {
        kill_tree(root);
        root = NULL;
    }
    return;
}

//----------  end of file avl_identifiers.c  -----------
