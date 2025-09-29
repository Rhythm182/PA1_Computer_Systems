/*
    Original author of the starter code
    Tanzir Ahmed
    Department of Computer Science & Engineering
    Texas A&M University
    Date: 2/8/20

    Please include your Name, UIN, and the date below
    Name: Rhythm Khandelwal
    UIN: 134003848
    Date: September 28th, 2025.
*/
#include "common.h"
#include "FIFORequestChannel.h"
#include <sys/wait.h>
#include <unistd.h>
#include <chrono>
#include <fstream>
#include <iostream>
#include <vector>
using namespace std;

int main (int argc, char *argv[]) {
    int opt;
    int p = -1;
    double t = -1;
    int e = -1;
    int m = MAX_MESSAGE;
    bool new_chan = false;
    vector<FIFORequestChannel*> channels;
    
    string filename = "";
    while ((opt = getopt(argc, argv, "p:t:e:f:m:c")) != -1) {
        switch (opt) {
            case 'p': p = atoi(optarg); break;
            case 't': t = atof(optarg); break;
            case 'e': e = atoi(optarg); break;
            case 'f': filename = optarg; break;
            case 'm': m = atoi(optarg); break;
            case 'c': new_chan = true; break;
        }
    }

    // Fork server
    pid_t pid = fork();
    if (pid == 0) {
        string m_str = to_string(m);
        char* args[] = {
            (char*)"./server",
            (char*)"-m",
            (char*)m_str.c_str(),
            NULL
        };
        if (execvp(args[0], args) == -1) {
            cerr << "Error: execvp failed\n";
            exit(1);
        }
    } else if (pid < 0) {
        cerr << "Error: fork failed\n";
        exit(1);
    }

    // Control channel
    FIFORequestChannel* control_chan =
        new FIFORequestChannel("control", FIFORequestChannel::CLIENT_SIDE);
    channels.push_back(control_chan);

    if (new_chan) {
        MESSAGE_TYPE nc = NEWCHANNEL_MSG;
        control_chan->cwrite(&nc, sizeof(MESSAGE_TYPE));
        char new_channel_name[256];
        control_chan->cread(new_channel_name, sizeof(new_channel_name));
        FIFORequestChannel* new_channel =
            new FIFORequestChannel(new_channel_name, FIFORequestChannel::CLIENT_SIDE);
        channels.push_back(new_channel);
        cout << "New channel created: " << new_channel_name << endl;
    }

    FIFORequestChannel* chan = channels.back();

    // Single data point
    if (p != -1 && t != -1 && e != -1) {
        char buf[MAX_MESSAGE];
        datamsg x(p, t, e);
        memcpy(buf, &x, sizeof(datamsg));
        chan->cwrite(buf, sizeof(datamsg));
        double reply;
        chan->cread(&reply, sizeof(double));
        cout << "For person " << p << ", at time " << t
             << ", the value of ecg " << e << " is " << reply << endl;
    }
    // Patient data (1000 points)
    else if (p != -1) {
        // Fallback filename if none provided
        string outname = filename.empty() ? "x" + to_string(p) + ".csv" : filename;
        ofstream outfile("received/" + outname);
        if (!outfile.is_open()) {
            cerr << "Error: Could not create output file " << outname << endl;
        } else {
            char buf[MAX_MESSAGE];
            for (int i = 0; i < 1000; i++) {
                double time_point = i * 0.004;
                datamsg x1(p, time_point, 1);
                memcpy(buf, &x1, sizeof(datamsg));
                chan->cwrite(buf, sizeof(datamsg));
                double ecg1_value;
                chan->cread(&ecg1_value, sizeof(double));

                datamsg x2(p, time_point, 2);
                memcpy(buf, &x2, sizeof(datamsg));
                chan->cwrite(buf, sizeof(datamsg));
                double ecg2_value;
                chan->cread(&ecg2_value, sizeof(double));

                // No forced formatting
                outfile << time_point << "," << ecg1_value << "," << ecg2_value << "\n";
            }
            outfile.close();
            cout << "Successfully collected 1000 data points for patient " << p
                 << " and saved to " << outname << endl;
        }
    }
    // File request
    else if (!filename.empty() && p == -1) {
        cout << "Requesting file: " << filename << endl;
        auto start_time = chrono::high_resolution_clock::now();

        filemsg fm(0, 0);
        int len = sizeof(filemsg) + (filename.size() + 1);
        char* buf2 = new char[len];
        memcpy(buf2, &fm, sizeof(filemsg));
        strcpy(buf2 + sizeof(filemsg), filename.c_str());
        chan->cwrite(buf2, len);

        __int64_t filesize = 0;
        chan->cread(&filesize, sizeof(__int64_t));
        cout << "File size: " << filesize << " bytes" << endl;

        if (filesize > 0) {
            ofstream outfile("received/" + filename, ios::binary);
            char* buf3 = new char[m];
            __int64_t bytes_received = 0;

            while (bytes_received < filesize) {
                int bytes_to_request = min((__int64_t)m, filesize - bytes_received);
                filemsg* file_req = (filemsg*)buf2;
                file_req->offset = bytes_received;
                file_req->length = bytes_to_request;

                chan->cwrite(buf2, len);
                chan->cread(buf3, bytes_to_request);
                outfile.write(buf3, bytes_to_request);
                bytes_received += bytes_to_request;

                if (filesize > 1000000) {
                    cout << "\rProgress: " << (bytes_received * 100 / filesize) << "%" << flush;
                }
            }

            if (filesize > 1000000) cout << endl;
            outfile.close();
            delete[] buf3;

            auto end_time = chrono::high_resolution_clock::now();
            auto duration =
                chrono::duration_cast<chrono::milliseconds>(end_time - start_time);
            cout << "File transfer completed successfully!" << endl;
            cout << "Time taken: " << duration.count() << " ms" << endl;
            cout << "Transfer rate: "
                 << (filesize / 1024.0 / 1024.0) / (duration.count() / 1000.0) << " MB/s"
                 << endl;
        } else {
            cerr << "Error: File not found or empty" << endl;
        }
        delete[] buf2;
    }

    // Close new channel if opened
    if (new_chan) {
        MESSAGE_TYPE quit_msg = QUIT_MSG;
        channels.back()->cwrite(&quit_msg, sizeof(MESSAGE_TYPE));
        delete channels.back();
        channels.pop_back();
        cout << "New channel closed and cleaned up" << endl;
    }

    // Close control channel
    MESSAGE_TYPE m_type = QUIT_MSG;
    channels[0]->cwrite(&m_type, sizeof(MESSAGE_TYPE));
    for (FIFORequestChannel* ch : channels) delete ch;

    int status;
    waitpid(pid, &status, 0);
    return 0;
}